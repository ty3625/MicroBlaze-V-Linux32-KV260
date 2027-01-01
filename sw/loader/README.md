# loader

`loader` places the OpenSBI, U-Boot, and Linux kernel images for MicroBlaze V in shared DDR from PS-side Linux on the KV260 through `/dev/mem`. Before running it, verify that DDR addresses `0x10000000` through `0x1FFFFFFF` are reserved when PS-side Linux boots.

## Build

From the repository root, build `loader` for AArch64 Linux with the `aarch64-linux-gnu-gcc` cross-compiler.

```bash
source /tools/Xilinx/2025.2/Vitis/settings64.sh
cd sw/loader
make
```

Transfer the generated `loader` binary and the required images to the KV260.

## Run

Specify the files in this order: `fw_jump.bin`, `u-boot.bin`, and `Image`. Run `loader` on the KV260 from the directory containing these files.

```bash
sudo ./loader fw_jump.bin u-boot.bin Image
```

The images are placed at the following addresses. The maximum size of each image is calculated from the addresses of adjacent images and the end of the reserved region.

| Image | Placement address | Maximum size |
|---|---:|---:|
| OpenSBI (`fw_jump.bin`) | `0x10000000` | `0x00400000` |
| U-Boot (`u-boot.bin`) | `0x10400000` | `0x00400000` |
| Linux kernel (`Image`) | `0x10800000` | `0x0F800000` |

At startup, `loader` first clears the entire reserved region: `0x10000000` bytes starting at `0x10000000`. It then writes each image. Run `loader` before every MicroBlaze V boot to initialize memory that may have been modified by the previous boot.
