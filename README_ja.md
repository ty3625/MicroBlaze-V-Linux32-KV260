# MicroBlaze-V-Linux32-KV260

  - [README in English](./README.md)

AMD Kria KV260 Vision AI Starter Kit の Programmable Logic (PL) に実装した 32-bit RISC-V ソフトコアプロセッサ **MicroBlaze V** で Linux を動かすためのハードウェア設計およびビルド手順です。

## このプロジェクトの特徴

- BusyBox を initramfs に組み込んで Linux を起動する、最小構成のデモです。
- Yocto Project などの統合ビルドシステムに依存せず、OpenSBI、U-Boot、Linux カーネル、BusyBox などを個別に取得・設定・ビルドします。
- 各コンポーネントの設定やビルド手順を追うことで、クロスコンパイルからブートの流れを段階的に把握できます。

## 開発環境

- **Target Board:** AMD Kria KV260 Vision AI Starter Kit
- **Target OS (PS):** [Certified Ubuntu 22.04 LTS for Xilinx Devices (Desktop)](https://ubuntu.com/download/amd#kria-k26)
- **Host PC:** x86_64 Linux PC
  - Host PCとKV260をLANで接続していること
- **AMD Design Tools:** Vivado / Vitis 2025.2

## ディレクトリ構成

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

`hw/` にはハードウェア設計の定義スクリプトがあります。
`sw/` にはソフトウェア関連のファイルと補助ツールがあります。デバイスツリーのパッチ、initramfs、イメージローダーを含みます。`download.sh` は OpenSBI、U-Boot、Linux カーネル、BusyBox のソースを取得します。

## ハードウェア構成

KV260 の Zynq UltraScale+ MPSoC PS と PL 上の MicroBlaze V を接続する構成です。

![FPGAのブロック図](./images/design_1.png)

### MicroBlaze V の構成

- **CPU:** MicroBlaze V (RV32IMAC、MMU有効、命令/データキャッシュ各32 KiB)
- **Clock:** 100 MHz
- **Interrupt Controller:** AXI Interrupt Controller
- **Timer:** AXI Timer
- **UART:** AXI UartLite、115200 bps

### PS との接続

| 用途 | 接続 |
|---|---|
| メモリ | MicroBlaze V → System Cache → PS の HP1 FPD → DDR4 |
| リセット制御 | PS → HPM0 LPD → PL 上の AXI GPIO → Processor System Reset → MicroBlaze V |
| シリアル通信 | PS 側と MicroBlaze V 側の AXI UartLite を相互接続 |
| クロック | PS の `pl_clk0` から PL に供給 |

### AXI アドレスマップ

#### PS 側

| IP | ベースアドレス |
|---|---:|
| AXI GPIO | `0x80000000` |
| AXI UartLite | `0x80010000` |

#### MicroBlaze V 側

| IP | ベースアドレス |
|---|---:|
| AXI UartLite | `0x40600000` |
| AXI Interrupt Controller | `0x41200000` |
| AXI Timer | `0x41C00000` |

## ソフトウェア構成

- OpenSBI → U-Boot → Linuxカーネルの順に多段ブートします。
- また、Linux のユーザー空間として BusyBox/initramfs も含まれます。
- 各イメージは、KV260 の PS 側 Linux で動作するイメージローダーにより、共有 DDR に配置されます。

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

- 各イメージの配置先は OpenSBI が `0x10000000`、U-Boot が `0x10400000`、Linux カーネル/initramfsが `0x10800000` です。

## ビルド手順

以下のコマンド例は、特に記載がない限りリポジトリのルートから実行します。各コードブロックは個別に実行してください。

### 1. ハードウェアのビルド

Vivado の環境を設定して、プロジェクトを生成します。

```bash
source /tools/Xilinx/2025.2/Vivado/settings64.sh
cd hw
vivado -mode batch -source microblaze-v-linux32-kv260.tcl
```

上記のコマンドを実行すると、プロジェクトのディレクトリ `hw/microblaze-v-linux32-kv260` が生成されます。Vivadoでその中のxprファイルを開きます。プロジェクトが開けたら、Flow navigatorから、[Program and Debug] → Generate Bitstream をクリックし、ビットストリームを生成します。

ビットストリームの生成が完了したら、メニューバーから`File → Export → Export Hardware`でXSAファイルをエクスポートします。`Pre-synthesis`を選び、他はすべてデフォルト値とします。

成功すると、ビットストリーム `hw/microblaze-v-linux32-kv260/hw/microblaze-v-linux32-kv260/microblaze-v-linux32-kv260.runs/impl_1/design_1_wrapper.bin` とXSA ファイル `hw/microblaze-v-linux32-kv260/design_1_wrapper.xsa` が生成されます。

### 2. デバイスツリーの生成

KV260 の PL オーバーレイ用デバイスツリーを生成し、DTB から DTBO に変換します。

```bash
cd microblaze-v-linux32-kv260
xsct -eval 'createdts -hw ./design_1_wrapper.xsa -out . -platform-name mydevice -git-branch xlnx_rel_v2025.2 -overlay'
cd mydevice/psu_cortexa53_0/device_tree_domain/bsp/
dtc -I dts -O dtb -o pl.dtbo -@ pl.dtsi
cd -
```

`dtc` で警告が表示されますが、無視します。生成された `mydevice/psu_cortexa53_0/device_tree_domain/bsp/pl.dtbo` が成果物です。

### 3. ホスト環境の準備

ソフトウェアのビルドに必要なパッケージをインストールします。例えばホストPCが Ubuntu 22.04 なら下記を実行します。

```bash
sudo apt update &&
sudo apt install -y git build-essential bison flex \
  python3 python3-setuptools python3-dev python3-venv libssl-dev \
  gnutls-dev cpio swig pkg-config libglib2.0-dev libyaml-dev bc
```

ソースコードを取得します。

```bash
cd sw
./download.sh
cd ..
```

Vitis 2025.2 の RISC-V 32-bit クロスコンパイラ (`riscv32-amd-linux-gnu-gcc`) を PATH に通します。

```bash
source /tools/Xilinx/2025.2/Vitis/settings64.sh
```

### 4. U-Boot のビルド

MicroBlaze V 向けのデバイスツリーのパッチを適用し、設定・ビルドを行います。パッチは未変更の U-Boot のソースコードに一度だけ適用します。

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

`sw/u-boot-xlnx/u-boot.bin` が成果物です。

### 6. OpenSBI のビルド

```bash
cd sw/opensbi
export ARCH=riscv
export CROSS_COMPILE=riscv32-amd-linux-gnu-
make PLATFORM=generic PLATFORM_RISCV_XLEN=32 FW_DYNAMIC=n FW_PAYLOAD=n \
  FW_TEXT_START=0x10000000 -j12 FW_JUMP_ADDR=0x10400000 \
  FW_FDT_PATH=../u-boot-xlnx/arch/riscv/dts/xilinx-mbv32.dtb
```

`sw/opensbi/build/platform/generic/firmware/fw_jump.bin` が成果物です。

### 7. BusyBox と initramfs のビルド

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

`sw/busybox/initramfs.cpio.gz` が成果物です。

### 8. Linux カーネルのビルド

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

`sw/linux-xlnx/arch/riscv/boot/Image` が成果物です。initramfs は `Image` に組み込まれています。

### 9. イメージローダーのビルド

```bash
cd sw/loader
make
```

`sw/loader/loader` が成果物です。

## KV260での実機起動

### 事前準備

#### 1. メモリ領域の予約

MicroBlaze V が使用する DDR 領域 `0x10000000`〜`0x1FFFFFFF` を、PS 側 Ubuntu の起動時に予約します。この設定は初回のみ行います。実行中のデバイスツリーを変更するだけでは、既に Ubuntu が使用しているメモリを安全に予約できないため、起動時に読み込む DTB を変更して再起動します。

まず、現在実行中のデバイスツリーを確認します。

```bash
sudo dtc -I fs -O dts /sys/firmware/devicetree/base > ~/running.dts
less ~/running.dts
sudo cat /proc/iomem
```

`~/running.dts` の`reserved-memory` の内容を確認します。認定Ubuntuの初期状態では、`pmu@7ff00000` のみがあるはずです。また、`cat /proc/iomem` で表示されるシステムメモリの割り当て範囲に `0x10000000`〜`0x1FFFFFFF` が含まれていないことを確認します。

問題なければ、`~/running.dts` に下記のように `mbv_ddr@10000000` を追加して、`~/modified.dts` に保存します。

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

アドレスの範囲が重ならなければ、他の項目があっても問題ありません。修正できたら、以下のコマンドを実行して `/boot/firmware/user-override.dtb` に修正したデバイスツリーを配置して、次回の起動時に読み込めるようにします。

```bash
sudo dtc -@ -I dts -O dtb -o ~/modified.dtb ~/modified.dts
sudo cp ~/modified.dtb /boot/firmware/user-override.dtb
```

警告が大量に表示されますが、エラーが無ければ問題ありません。PS側Ubuntuを`sudo shutdown -r now` で再起動した後、以下のコマンドを実行して、システムメモリの割り当てを確認します。

```bash
sudo less /proc/iomem
```

表示されたアドレスの中に、`10000000-1fffffff : reserved` があれば正しく予約されています。

もし予約されていなければ、再度実行中のデバイスツリーを出力して `reserved-memory` に変更が正しく反映されているか確認します。また `u-boot` の起動ログに `Loading user-override.dtb` というメッセージが存在するか、`dmesg` で何かエラーが無いか、確認します。

```bash
sudo dtc -I fs -O dts /sys/firmware/devicetree/base > ~/running_modified.dts
less ~/running_modified.dts
sudo dmesg
```

#### 2. 成果物の転送

ビルドの成果物をホストPCから KV260 に転送します。下記は `sftp` を用いる例です。プロジェクトルートから実行します。`<KV260_IP_ADDRESS>` は実際のKV260のIPアドレスに置き換えます。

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

この例では、`~/mbv_linux32/` に成果物を保存します。

#### 3. オーバーレイの登録

KV260 の PS 側 Ubuntu で対象のハードウェアオーバーレイを登録します。アプリケーション名を `mbv-linux32` とします。以下をPS 側 Ubuntuにログインして実行します。

```bash
sudo mkdir -p /lib/firmware/xilinx/mbv-linux32
echo '{ "shell_type" : "XRT_FLAT", "num_slots": "1 "}' | sudo tee /lib/firmware/xilinx/mbv-linux32/shell.json
sudo cp ~/mbv_linux32/design_1_wrapper.bin /lib/firmware/xilinx/mbv-linux32/
sudo cp ~/mbv_linux32/pl.dtbo /lib/firmware/xilinx/mbv-linux32/
```

ビットストリームまたはデバイスツリーを更新したときは、当該ファイルをコピーし直します。

### 起動手順

以下を KV260 の PS 側 Ubuntuにログインして実行します。

1. `xmutil` でビットストリームをロードします。

   ```bash
   sudo xmutil unloadapp
   sudo xmutil loadapp mbv-linux32
   ```

   `loaded to slot 0` と表示されればロード成功です。

2. イメージローダーを実行し、共有 DDR に各イメージを配置します。

   ```bash
   cd ~/mbv_linux32
   sudo ./loader fw_jump.bin u-boot.bin Image
   ```

3. minicomを起動します。

   ```bash
   sudo apt update && sudo apt install -y minicom  # 初回のみ
   minicom -D /dev/ttyUL0
   ```

4. ssh などの別のセッションでログインし、MicroBlaze V のリセットを解除して起動を開始します。

   ```bash
   sudo busybox devmem 0x80000000 w 1
   ```

5. minicom のコンソールに起動メッセージが表示されます。

### 注意点
- MicroBlaze V を起動する前には、毎回 `loader` を実行してください。前回の起動で変更されたメモリを初期化するためです。

## 動作確認ログ

KV260 実機で取得した起動ログの例は [logs/microblaze-v-kv260-boot.txt](./logs/microblaze-v-kv260-boot.txt) を参照してください。

## ライセンス
- `sw/patch/u-boot/xilinx-mbv32-kv260.patch`：GPL 2.0 ライセンス
- `sw/loader`：MIT ライセンス
