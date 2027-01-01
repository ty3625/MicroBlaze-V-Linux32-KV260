# MicroBlaze-V-Linux32-KV260

  - [日本語版 README](./README_ja.md)

This project contains the hardware design and build procedures for running Linux on the **MicroBlaze V**, a 32-bit RISC-V soft-core processor implemented in the Programmable Logic (PL) of the AMD Kria KV260 Vision AI Starter Kit.

## Features

- This minimal demo boots Linux with BusyBox included in an initramfs.
- It does not depend on an integrated build system such as the Yocto Project. OpenSBI, U-Boot, the Linux kernel, and BusyBox are obtained, configured, and built individually.
- By following the configuration and build procedures for each component, you can understand the complete flow from cross-compilation to booting step by step.

## Development Environment

- **Target board:** AMD Kria KV260 Vision AI Starter Kit
- **Target OS (PS):** [Certified Ubuntu 22.04 LTS for Xilinx Devices (Desktop)](https://ubuntu.com/download/amd#kria-k26)
- **Host PC:** x86_64 Linux PC
  - The host PC and KV260 must be connected over a LAN.
- **AMD design tools:** Vivado / Vitis 2025.2

## Directory Structure

```text
.
├── hw/
│   └── microblaze-v-linux32-kv260.tcl
├── sw/
│   ├── download.sh
│   ├── initramfs/
│   ├── patch/
│   │   └── u-boot/
│   └── loader/
├── logs/
│   └── microblaze-v-kv260-boot.txt
└── README.md
```

The `hw/` directory contains the hardware design definition scripts.

The `sw/` directory contains software-related files and helper tools, including the device-tree patch, initramfs, and image loader. `download.sh` downloads the OpenSBI, U-Boot, Linux kernel, and BusyBox source code.

## Hardware Configuration

This configuration connects the Zynq UltraScale+ MPSoC PS on the KV260 to MicroBlaze V implemented in the PL.

![FPGA block diagram](./images/design_1.png)

### MicroBlaze V Configuration

- **CPU:** MicroBlaze V (RV32IMAC, MMU enabled, 32 KiB instruction cache and 32 KiB data cache)
- **Clock:** 100 MHz
- **Interrupt controller:** AXI Interrupt Controller
- **Timer:** AXI Timer
- **UART:** AXI UartLite, 115200 baud

### PS Connections

| Purpose | Connection |
|---|---|
| Memory | MicroBlaze V -> System Cache -> HP1 FPD on PS -> DDR4 |
| Reset control | PS -> HPM0 LPD -> AXI GPIO in PL -> Processor System Reset -> MicroBlaze V |
| Serial communication | AXI UartLite on the PS is connected to the AXI UartLite on the MicroBlaze V side |
| Clock | Supplied to the PL from `pl_clk0` on the PS |

### AXI Address Map

#### PS Side

| IP | Base address |
|---|---:|
| AXI GPIO | `0x80000000` |
| AXI UartLite | `0x80010000` |

#### MicroBlaze V Side

| IP | Base address |
|---|---:|
| AXI UartLite | `0x40600000` |
| AXI Interrupt Controller | `0x41200000` |
| AXI Timer | `0x41C00000` |

## Software Configuration

- The system uses a multi-stage boot sequence: OpenSBI -> U-Boot -> Linux kernel.
- The Linux user space includes BusyBox and the initramfs.
- An image loader running on Linux in the KV260 PS loads each image into shared DDR.

```mermaid
flowchart TB
    subgraph transfer["Image transfer"]
        direction LR
        loader["PS Linux: loader"] --> ddr["Load images into shared DDR"]
    end
    subgraph boot["Boot process"]
        direction LR
        reset["PS controls AXI GPIO: Release MicroBlaze V reset"] --> opensbi["OpenSBI<br/>M-mode firmware / SBI"]
        opensbi --> uboot["U-Boot<br/>S-mode bootloader"]
        uboot --> linux["Linux kernel"]
        linux --> initramfs["BusyBox initramfs"]
    end
    transfer ~~~ boot
```

- The image load addresses are `0x10000000` for OpenSBI, `0x10400000` for U-Boot, and `0x10800000` for the Linux kernel/initramfs.

## Build

Run the following commands from the repository root unless otherwise specified. Execute each code block separately.

### 1. Build the Hardware

Set up the Vivado environment and generate the project.

```bash
source /tools/Xilinx/2025.2/Vivado/settings64.sh
cd hw
vivado -mode batch -source microblaze-v-linux32-kv260.tcl
```

After running the commands, the project directory `hw/microblaze-v-linux32-kv260` is generated. Open the `.xpr` file in that directory with Vivado. Once the project opens, click **Flow Navigator -> Program and Debug -> Generate Bitstream** to generate the bitstream.

After the bitstream is generated, select **File -> Export -> Export Hardware** in the menu bar. Select **Pre-synthesis** and leave all other values at their defaults.

On success, the bitstream `hw/microblaze-v-linux32-kv260/hw/microblaze-v-linux32-kv260/microblaze-v-linux32-kv260.runs/impl_1/design_1_wrapper.bin` and XSA file `hw/microblaze-v-linux32-kv260/design_1_wrapper.xsa` are generated.

### 2. Generate the Device Tree

Generate the device tree for the KV260 PL overlay and convert the DTB to DTBO.

```bash
cd microblaze-v-linux32-kv260
xsct -eval 'createdts -hw ./design_1_wrapper.xsa -out . -platform-name mydevice -git-branch xlnx_rel_v2025.2 -overlay'
cd mydevice/psu_cortexa53_0/device_tree_domain/bsp/
dtc -I dts -O dtb -o pl.dtbo -@ pl.dtsi
cd -
```

Warnings from `dtc` can be ignored. The generated output is `mydevice/psu_cortexa53_0/device_tree_domain/bsp/pl.dtbo`.

### 3. Prepare the Host Environment

Install the packages required to build the software. For example, on Ubuntu 22.04, run:

```bash
sudo apt update &&
sudo apt install -y git build-essential bison flex \
  python3 python3-setuptools python3-dev python3-venv libssl-dev \
  gnutls-dev cpio swig pkg-config libglib2.0-dev libyaml-dev bc
```

Download the source code.

```bash
cd sw
./download.sh
cd ..
```

Add the Vitis 2025.2 RISC-V 32-bit cross compiler (`riscv32-amd-linux-gnu-gcc`) to `PATH`.

```bash
source /tools/Xilinx/2025.2/Vitis/settings64.sh
```

### 4. Build U-Boot

Apply the device-tree patch for MicroBlaze V, configure it, and build it. Apply the patch only once to an unmodified U-Boot source tree.

```bash
cd sw/u-boot-xlnx
git apply --check ../patch/u-boot/xilinx-mbv32-kv260.patch
git apply ../patch/u-boot/xilinx-mbv32-kv260.patch

export ARCH=riscv
export CROSS_COMPILE=riscv32-amd-linux-gnu-
make xilinx_mbv32_smode_defconfig

./scripts/config --set-val CONFIG_TEXT_BASE 0x10400000
./scripts/config --set-val CONFIG_CUSTOM_SYS_INIT_SP_ADDR 0x10400000
./scripts/config --set-str CONFIG_BOOTCOMMAND 'booti 10800000 - ${fdtcontroladdr}'

make -j
```

The output is `sw/u-boot-xlnx/u-boot.bin`.

### 6. Build OpenSBI

```bash
cd sw/opensbi
export ARCH=riscv
export CROSS_COMPILE=riscv32-amd-linux-gnu-
make PLATFORM=generic PLATFORM_RISCV_XLEN=32 FW_DYNAMIC=n FW_PAYLOAD=n \
  FW_TEXT_START=0x10000000 -j12 FW_JUMP_ADDR=0x10400000 \
  FW_FDT_PATH=../u-boot-xlnx/arch/riscv/dts/xilinx-mbv32.dtb
```

The output is `sw/opensbi/build/platform/generic/firmware/fw_jump.bin`.

### 7. Build BusyBox and the initramfs

```bash
cd sw/busybox
export ARCH=riscv
export CROSS_COMPILE=riscv32-amd-linux-gnu-
make defconfig

sed -i 's/^# CONFIG_STATIC is not set$/CONFIG_STATIC=y/' .config
sed -i 's|^CONFIG_EXTRA_CFLAGS=.*$|CONFIG_EXTRA_CFLAGS="-march=rv32imac -mabi=ilp32"|' .config
make oldconfig
make install -j

cd _install
cp ../../initramfs/init .
chmod a+x init
find . -print0 | cpio --null -ov --format=newc | gzip -9 > ../initramfs.cpio.gz
```

The output is `sw/busybox/initramfs.cpio.gz`.

### 8. Build the Linux Kernel

```bash
cd sw/linux-xlnx
export ARCH=riscv
export CROSS_COMPILE=riscv32-amd-linux-gnu-
make rv32_defconfig

./scripts/config --enable CONFIG_SERIAL_UARTLITE
./scripts/config --enable CONFIG_SERIAL_UARTLITE_CONSOLE
./scripts/config --enable CONFIG_XILINX_INTC
./scripts/config --enable CONFIG_IRQCHIP_XILINX_INTC_MODULE_SUPPORT_EXPERIMENTAL
./scripts/config --disable CONFIG_RISCV_PMU
./scripts/config --set-str CONFIG_INITRAMFS_SOURCE '../busybox/initramfs.cpio.gz'

make olddefconfig
make -j
```

The output is `sw/linux-xlnx/arch/riscv/boot/Image`. The initramfs is embedded in `Image`.

### 9. Build the Image Loader

```bash
cd sw/loader
make
```

The output is `sw/loader/loader`.

## Booting on the KV260

### Preparation

#### 1. Reserve the Memory Region

Reserve the DDR region `0x10000000`-`0x1FFFFFFF`, used by MicroBlaze V, during PS-side Ubuntu startup. This configuration is performed only once. Changing the running device tree is not sufficient to safely reserve memory already used by Ubuntu, so modify the DTB loaded at boot and reboot the system.

First, dump and inspect the currently running device tree.

```bash
sudo dtc -I fs -O dts /sys/firmware/devicetree/base > ~/running.dts
less ~/running.dts
sudo cat /proc/iomem
```

Check the `reserved-memory` node in `~/running.dts`. In a clean Certified Ubuntu installation, it should contain only `pmu@7ff00000`. In the system memory allocation displayed by `cat /proc/iomem`, confirm that the range `0x10000000`-`0x1FFFFFFF` is not included.

If no conflicts exist, add `mbv_ddr@10000000` to `~/running.dts` as shown below and save the result as `~/modified.dts`.

```dts
  ...
	reserved-memory {
		#address-cells = <0x02>;
		#size-cells = <0x02>;
		ranges;

		mbv_ddr@10000000 {
			reg = <0x00000000 0x10000000 0x00000000 0x10000000>;
			no-map;
		};

		pmu@7ff00000 {
			reg = <0x00 0x7ff00000 0x00 0x100000>;
			phandle = <0x7a>;
			no-map;
		};
	};
  ...
```

Other entries do not cause problems as long as their address ranges do not overlap. After editing, run the following commands to install the modified device tree at `/boot/firmware/user-override.dtb` so that it is loaded on the next boot.

```bash
sudo dtc -@ -I dts -O dtb -o ~/modified.dtb ~/modified.dts
sudo cp ~/modified.dtb /boot/firmware/user-override.dtb
```

Many warnings may be printed, but they are harmless if there are no errors. Reboot PS-side Ubuntu with `sudo shutdown -r now`, then run the following command to verify the system memory allocation.

```bash
sudo less /proc/iomem
```

If `10000000-1fffffff : reserved` appears in the address list, the memory region is reserved correctly.

If it is not reserved, dump the running device tree again and verify that `reserved-memory` contains the change. Also check for `Loading user-override.dtb` in the U-Boot boot log and for any errors in `dmesg`.

```bash
sudo dtc -I fs -O dts /sys/firmware/devicetree/base > ~/running_modified.dts
less ~/running_modified.dts
sudo dmesg
```

#### 2. Transfer the Build Outputs

Transfer the build outputs from the host PC to the KV260. The following example uses `sftp`. Run it from the project root and replace `<KV260_IP_ADDRESS>` with the actual IP address of the KV260.

```bash
sftp -b - ubuntu@<KV260_IP_ADDRESS> << 'EOF'
-mkdir mbv_linux32
cd mbv_linux32
put hw/microblaze-v-linux32-kv260/microblaze-v-linux32-kv260/microblaze-v-linux32-kv260.runs/impl_1/design_1_wrapper.bin
put mydevice/psu_cortexa53_0/device_tree_domain/bsp/pl.dtbo
put sw/opensbi/build/platform/generic/firmware/fw_jump.bin
put sw/u-boot-xlnx/u-boot.bin
put sw/linux-xlnx/arch/riscv/boot/Image
put sw/loader/loader
EOF
```

In this example, the build outputs are stored in `~/mbv_linux32/`.

#### 3. Register the Overlay

Register the target hardware overlay in Ubuntu on the KV260 PS. Use `mbv-linux32` as the application name. Log in to PS-side Ubuntu and run:

```bash
sudo mkdir -p /lib/firmware/xilinx/mbv-linux32
echo '{ "shell_type" : "XRT_FLAT", "num_slots": "1 "}' | sudo tee /lib/firmware/xilinx/mbv-linux32/shell.json
sudo cp ~/mbv_linux32/design_1_wrapper.bin /lib/firmware/xilinx/mbv-linux32/
sudo cp ~/mbv_linux32/pl.dtbo /lib/firmware/xilinx/mbv-linux32/
```

If the bitstream or device tree is updated, copy the corresponding files again.

### Boot Procedure

Log in to Ubuntu on the KV260 PS and run the following steps.

1. Use `xmutil` to load the bitstream.

   ```bash
   sudo xmutil unloadapp
   sudo xmutil loadapp mbv-linux32
   ```

   Loading is successful if `loaded to slot 0` is displayed.

2. Run the image loader to place each image in shared DDR.

   ```bash
   cd ~/mbv_linux32
   sudo ./loader fw_jump.bin u-boot.bin Image
   ```

3. Start minicom.

   ```bash
   sudo apt update && sudo apt install -y minicom  # First time only
   minicom -D /dev/ttyUL0
   ```

4. In another session logged in through SSH, release the MicroBlaze V reset to start the boot process.

   ```bash
   sudo busybox devmem 0x80000000 w 1
   ```

5. The boot messages will appear in the minicom console.

### Notes

- Always run `loader` before starting MicroBlaze V. This initializes memory that may have been modified during the previous boot.

## Boot Test Log

See [logs/microblaze-v-kv260-boot.txt](./logs/microblaze-v-kv260-boot.txt) for an example boot log captured on the KV260.

## License

- `sw/patch/u-boot/xilinx-mbv32-kv260.patch`: GPL 2.0
- `sw/loader`: MIT License
