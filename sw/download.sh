#!/bin/sh

# OpenSBI
git clone --depth 1 -b v1.9 https://github.com/riscv-software-src/opensbi.git

# U-Boot
git clone --depth 1 -b xlnx_rebase_v2025.01_2025.2 https://github.com/Xilinx/u-boot-xlnx.git

# Linux kernel
git clone --depth 1 -b xlnx_rebase_v6.12_2025.2 https://github.com/Xilinx/linux-xlnx.git

# BusyBox
git clone --depth 1 -b 1_36_1 https://github.com/mirror/busybox.git
