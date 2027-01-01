// SPDX-License-Identifier: MIT
/*
 * Clears the reserved DDR region and loads the firmware, U-Boot, and
 * Linux image into their configured physical addresses.
 *
 * TY <verne.ty3625@gmail.com>
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <inttypes.h>
#include <limits.h>
#include <sys/mman.h>
#include <sys/stat.h>

#define DEVMEM "/dev/mem"

#define FW_ADDR    0x10000000ULL
#define UBOOT_ADDR 0x10400000ULL
#define IMAGE_ADDR 0x10800000ULL

#define RESERVED_SIZE 0x10000000ULL  // 10000000-1fffffff : reserved
#define RESERVED_ADDR_END_EXCLUSIVE (FW_ADDR + RESERVED_SIZE)

#if FW_ADDR >= UBOOT_ADDR || UBOOT_ADDR >= IMAGE_ADDR || IMAGE_ADDR >= RESERVED_ADDR_END_EXCLUSIVE
#error "Image addresses must be strictly increasing within the reserved region"
#endif

#define FW_MAX_SIZE    (UBOOT_ADDR - FW_ADDR)
#define UBOOT_MAX_SIZE (IMAGE_ADDR - UBOOT_ADDR)
#define IMAGE_MAX_SIZE (RESERVED_ADDR_END_EXCLUSIVE - IMAGE_ADDR)

struct image {
    const char *name;
    uint64_t addr;
    uint64_t max_size;
    uint64_t size;
};

static int get_file_size(struct image *img)
{
    struct stat st;

    if (stat(img->name, &st) < 0) {
        perror(img->name);
        return -1;
    }

    if (!S_ISREG(st.st_mode) || st.st_size <= 0) {
        fprintf(stderr, "Invalid file: %s\n", img->name);
        return -1;
    }

    img->size = (uint64_t)st.st_size;

    if (img->size > img->max_size) {
        fprintf(stderr,
                "ERROR: %s is too large: %" PRIu64
                " bytes (0x%" PRIx64 "), maximum is 0x%" PRIx64 "\n",
                img->name, img->size, img->size, img->max_size);
        return -1;
    }

    return 0;
}

static int load_image(int memfd, const struct image *img, long page_size)
{
    uint64_t mask = (uint64_t)page_size - 1;
    uint64_t aligned_addr = img->addr & ~mask;
    uint64_t offset = img->addr - aligned_addr;
    uint64_t map_size = offset + img->size;
    uint64_t aligned_size = (map_size + mask) & ~mask;

    int fd = open(img->name, O_RDONLY);
    if (fd < 0) {
        perror(img->name);
        return -1;
    }

    void *map = mmap(NULL, (size_t)aligned_size,
               PROT_READ | PROT_WRITE,
               MAP_SHARED, memfd, (off_t)aligned_addr);

    if (map == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return -1;
    }

    uint8_t *dst = (uint8_t *)map + offset;
    uint64_t remaining = img->size;

    while (remaining > 0) {
        ssize_t n = read(fd, dst, (size_t)remaining);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("read");
            munmap(map, (size_t)aligned_size);
            close(fd);
            return -1;
        }

        if (n == 0) {
            fprintf(stderr, "Unexpected EOF: %s\n", img->name);
            munmap(map, (size_t)aligned_size);
            close(fd);
            return -1;
        }

        dst += n;
        remaining -= (uint64_t)n;
    }

    close(fd);

    if (munmap(map, (size_t)aligned_size) < 0) {
        perror("munmap");
        return -1;
    }

    printf("Loaded: %-12s  Address: 0x%08" PRIx64
           "  Size: %" PRIu64 " bytes (0x%" PRIx64 ")\n",
           img->name, img->addr, img->size, img->size);

    return 0;
}

int main(int argc, char *argv[])
{
    const struct image zero_region = {
        .name = "/dev/zero",
        .addr = FW_ADDR,
        .size = RESERVED_SIZE
    };
    struct image images[] = {
        {
            .name = NULL,
            .addr = FW_ADDR,
            .max_size = FW_MAX_SIZE
        },
        {
            .name = NULL,
            .addr = UBOOT_ADDR,
            .max_size = UBOOT_MAX_SIZE
        },
        {
            .name = NULL,
            .addr = IMAGE_ADDR,
            .max_size = IMAGE_MAX_SIZE
        }
    };
    const size_t image_count = sizeof(images) / sizeof(images[0]);

    if (argc != 4) {
        fprintf(stderr,
                "Usage: %s fw_jump.bin u-boot.bin Image\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    images[0].name = argv[1];
    images[1].name = argv[2];
    images[2].name = argv[3];

    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0 ||
        ((uint64_t)page_size & ((uint64_t)page_size - 1)) != 0) {
        fprintf(stderr, "Invalid page size\n");
        return EXIT_FAILURE;
    }

    /* Check all files before writing anything. */
    for (size_t i = 0; i < image_count; i++) {
        if (get_file_size(&images[i]) < 0) {
            return EXIT_FAILURE;
        }
    }

    /* Check that the specified regions do not overlap. */
    for (size_t i = 0; i < image_count; i++) {
        if (images[i].addr > UINT64_MAX - images[i].size) {
            fprintf(stderr, "Address overflow: %s\n", images[i].name);
            return EXIT_FAILURE;
        }

        for (size_t j = i + 1; j < image_count; j++) {
            uint64_t end_i = images[i].addr + images[i].size;
            uint64_t end_j = images[j].addr + images[j].size;

            if (images[i].addr < end_j && images[j].addr < end_i) {
                fprintf(stderr, "Memory regions overlap: %s and %s\n",
                        images[i].name, images[j].name);
                return EXIT_FAILURE;
            }
        }
    }

    int memfd = open(DEVMEM, O_RDWR | O_SYNC);
    if (memfd < 0) {
        perror("open " DEVMEM);
        return EXIT_FAILURE;
    }

    printf("\nClearing DDR region...\n");

    if (load_image(memfd, &zero_region, page_size) < 0) {
        close(memfd);
        return EXIT_FAILURE;
    }

    printf("DDR zero-clear completed.\n\n");

    printf("Loading binaries into physical DDR memory...\n");

    for (size_t i = 0; i < image_count; i++) {
        if (load_image(memfd, &images[i], page_size) < 0) {
            close(memfd);
            return EXIT_FAILURE;
        }
    }

    close(memfd);

    printf("All images loaded successfully.\n");
    return EXIT_SUCCESS;
}
