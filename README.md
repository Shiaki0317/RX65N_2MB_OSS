# RX65N-2MB 開発環境とサンプル (GCC / Make / VS Code)

Renesas Starter Kit+ for RX65N-2MBのプログラムを、LinuxのGCC、Make、VS Codeで開発するためのサンプル集です。LEDの点滅から始めて、FreeRTOS、USB機器、USBホストまで順に学べます。

- ビルド、書き込み、デバッグをコマンドラインかVS Codeで行える (e² studioのIDEは起動しない)
- 基板がなくても、GDB内蔵のシミュレータで動きを確かめられる
- 起動処理、FreeRTOS、USBの仕組みを説明した日本語の資料がある

個人の学習用に作成したもので、ルネサス エレクトロニクスの公式の成果物ではありません。

## 内容

| フォルダ | 内容 | 使っているもの |
| --- | --- | --- |
| [demo](demo/README.md) | LEDとスイッチのデモ。環境構築の確認に使う | なし (ベアメタル) |
| [rtos](rtos/README.md) | 同じデモをタスクに分けたもの | FreeRTOS |
| [template](template/README.md) | 新しいプログラムを作るときのひな形 | FreeRTOS |
| [usb/cdc_echo](usb/cdc_echo/README.md) | USB仮想シリアルポート。送った文字がそのまま返る | FreeRTOS、TinyUSB |
| [usb/cdc_led](usb/cdc_led/README.md) | PCから送った文字でLEDを操作する | FreeRTOS、TinyUSB |
| [usb/hid_keyboard](usb/hid_keyboard/README.md) | スイッチを押すと文字が入力されるUSBキーボード | FreeRTOS、TinyUSB |
| [usb/msc_ramdisk](usb/msc_ramdisk/README.md) | 基板のRAMに保存するUSBメモリ | FreeRTOS、TinyUSB |
| [usb/host_demo](usb/host_demo/README.md) | 基板にキーボードやUSBメモリをつなぐ (ホスト)。USBハブを使えば2台まで。**ジャンパの変更が必要** | FreeRTOS、TinyUSB |
| [usb_no_rtos](usb_no_rtos/doc/README.md) | `usb`と同じ5つのサンプルとひな形を、RTOSを使わずに作り直したもの。`host_demo`は**ジャンパの変更が必要** | TinyUSB |
| [self_usb](self_usb/README.md) | USBのライブラリを自作し、`usb`と同じ5つのサンプルを動かすもの。`host_demo`は**ジャンパの変更が必要** | FreeRTOS、自作ライブラリ |
| [self_usb_no_rtos](self_usb_no_rtos/README.md) | 同じ自作ライブラリと5つのサンプルを、RTOSを使わずに動かすもの | 自作ライブラリ |

初めての人は、[USBチュートリアル](usb_tutorial/README.md)から始めてください。環境構築から`usb`の5つのサンプルまでを、8つのステップで順に作りながら学べます。最初に、USBと開発環境の技術の[全体像](usb_tutorial/00_全体像.md)を示しています。RTOSを使わずに学びたい人には、同じ構成の[USBチュートリアル (RTOSなし)](usb_no_rtos_tutorial/README.md)があります。

`create_usb_data_files.sh`は、`host_demo`で多数のファイルの表示を試すための道具です。指定したフォルダに、小さなファイルを100個作ります。使い方は`bash create_usb_data_files.sh USBメモリのフォルダ`です。

## 必要なもの

| 種類 | 内容 |
| --- | --- |
| 基板 | Renesas Starter Kit+ for RX65N-2MB (R5F565NEDDFC) と専用電源 |
| エミュレータ | E2 Lite |
| PC | Linux (Ubuntu 26.04、x86_64で確認) |
| コンパイラ | GCC for Renesas RX 14.2.0.202511-GNURX。e² studioに含まれるものを使う |
| その他 | GNU Make、Python 3、unzip、psmisc。VS Codeを使う場合はC/C++拡張 |

シミュレータで試すだけなら、基板とE2 Liteは不要です。コンパイラの入手や設定は、[環境構築手順](demo/doc/01_環境構築手順.md)を参照してください。

## 始め方

### 1. 取得する

```bash
git clone https://github.com/Shiaki0317/RX65N_2MB_OSS.git
cd RX65N_2MB_OSS
```

FreeRTOSとTinyUSBのソースも含まれているので、別に取得する必要はありません。

資料の中の「`OSS`フォルダ」は、このフォルダ (`RX65N_2MB_OSS`) のことです。

### 2. 基板なしで試す

```bash
cd demo
make
make test-sim
```

`OK: シミュレータ検証 26項目 + UART出力`と表示されれば成功です。

### 3. 基板で動かす

初回だけ、書き込みの準備をします。

```bash
make debugger                   # E2 Lite用GDBサーバーを展開 (プロジェクトごとに必要)
sudo scripts/install_udev.sh    # E2 Liteを一般ユーザーで使えるようにする (PCごとに1回)
```

[基板を接続](demo/doc/01_環境構築手順.md#5-基板の接続)してから、書き込んで動かします。**基板に入っているプログラムは書き換えられます。**

```bash
make run                        # Ctrl+Cで終了
```

LED0〜3が順に点灯します。終了するとマイコンも止まります。

### 共通のコマンド

各プロジェクトのフォルダで実行します。

| コマンド | 内容 | 基板 |
| --- | --- | --- |
| `make` | ビルド | 不要 |
| `make test-sim` | シミュレータで検証 | 不要 |
| `make run` | 書き込んで動かす | 必要 |
| `make flash` | 書き込みのみ | 必要 |
| `make test-hw` | 書き込んで実機で自動検証 | 必要 |

VS Codeでは、`demo`などの中ではなく`RX65N_2MB_OSS`フォルダを開きます。F5でデバッグできます。

## 資料

| 知りたいこと | 資料 |
| --- | --- |
| 環境構築からUSBまでを、順を追って学ぶ方法 | [USBチュートリアル](usb_tutorial/README.md)、[RTOSなし版](usb_no_rtos_tutorial/README.md) |
| 自作したUSBライブラリの仕組み、自分の機器の作り方、試験の結果 | [解説書](self_usb/doc/01_解説書.md)、[手順書](self_usb/doc/02_手順書.md)、[試験結果](self_usb/doc/04_試験結果.md)、[RTOSなし版](self_usb_no_rtos/doc/README.md) |
| USBのライブラリを、TinyUSBを使わずに自分で書く方法 | [自作ライブラリのチュートリアル](self_usb_tutorial/README.md)、[RTOSなし版](self_usb_no_rtos_tutorial/README.md) |
| 環境の作り方、接続できないときの対処 | [環境構築手順](demo/doc/01_環境構築手順.md) |
| 全プロジェクトに共通の仕組み (Makefile、リンカスクリプト、startup.S、vectors.c、board.c、main.c、app.c、usb_port.c、usb_descriptors.c、tusb_config.h、FreeRTOS、デバッガの設定、デバッグ用スクリプト) | [共通の仕組み](doc/README.md) |
| 使っているFreeRTOSとTinyUSBの版、最新版への変え方 | [環境構築手順の7章](demo/doc/01_環境構築手順.md#7-freertosとtinyusbの版) |
| 電源投入から動き出すまで、レジスタ設定、リンカスクリプト、ベクタ表 | [起動処理の解説](template/doc/起動処理の解説.md) |
| クロックと周辺回路 (シリアル、タイマ、USBなど) を、なぜその値に設定したか | [ハードウェア設定の解説](template/doc/ハードウェア設定の解説.md) |
| FreeRTOSの仕組み | [rtosの解説書](rtos/doc/01_解説書.md) |
| プログラムのどこを変えると、動作がどう変わるか | [変更ガイド](template/doc/変更ガイド.md) |
| USBの仕組みと、USB機器やホストの作り方 | [USBの解説書](usb/doc/01_解説書.md)、[手順書](usb/doc/02_手順書.md) |
| USBの各サンプルで実施した内容と確認の結果 | [USBの実施内容](usb/doc/03_実施内容.md)、[host_demoの試験結果](usb/doc/04_試験結果.md) |
| RTOSを使わずにUSBを動かす方法、RTOSありとの違い | [解説書](usb_no_rtos/doc/01_解説書.md)、[移し方の手順書](usb_no_rtos/doc/02_手順書.md)、[実施内容](usb_no_rtos/doc/03_実施内容.md) |
| USBの各サンプルの、コードの差分、そうした理由、参考にしたもの | [USBの実装解説](usb/doc/05_実装解説/README.md) |

## 注意

- `host_demo` (`usb`と`usb_no_rtos`の両方) だけは、ジャンパの位置が他のサンプルと違います。**変える前に電源を切り、USB0_2のケーブルを抜いてください。** PCとつないだままだと、両方の5Vがぶつかり、PCや基板が壊れる恐れがあります。手順は[host_demoの準備](usb/host_demo/README.md#準備-ジャンパを変える)にあります。
- USB機器のサンプルのベンダーID (`cafe`) は学習用です。製品には使えません。
- オプション設定メモリ (0xFE7F5D00〜) には、意図的に何も書き込んでいません。ID保護などを誤って設定すると、基板に接続できなくなる恐れがあります。

## ライセンス

[MIT License](LICENSE)です。`iodefine.h` (BSD-3-Clause)、FreeRTOS (MIT)、TinyUSB (MIT) には、それぞれのライセンスが適用されます。詳しくは[THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)を参照してください。
