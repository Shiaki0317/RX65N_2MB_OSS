# USB仮想シリアルポート (TinyUSB + template)

RSK+ RX65N-2MBを、PCから仮想シリアルポート (CDC) として見えるUSB機器にします。PCから送った文字が、そのまま返ります。
[template](../../template/README.md) (FreeRTOS) をコピーし、[TinyUSB](https://github.com/hathach/tinyusb)を加えたものです。USBの仕組みは[解説書](../doc/01_解説書.md)を参照してください。

## 動作

| 見る所 | 正常な動作 |
| --- | --- |
| LED0 (緑) | 500msごとに点灯と消灯を繰り返す (プログラムが動いている) |
| LED1 (橙) | PCに認識されている間、点灯する |
| G1CUSB0のシリアル (115200bps) | `RX65N USB CDC echo`、`USB: mounted`、抜くと`USB: unmounted` |
| PCの`lsusb` | `cafe:4001` (学習用の番号。製品には使えない) |

## 接続

- PWR: 5V電源、E1コネクタ: E2 Lite、G1CUSB0: PC、**USB0_2: PC** (データ通信に対応したMini-Bケーブル)
- ジャンパは出荷時のまま: J7=2-3、J16=1-2

## コマンド

| 操作 | コマンド | 基板 |
| --- | --- | --- |
| ビルド | `make` | 不要 |
| 起動と点滅の検証 (USB回路は再現されない) | `make test-sim` | 不要 |
| PCとのUSB通信まで含めた検証 | `make test-hw` | 必要 |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) | 必要 |

`make run`の実行中に、別のターミナルで送受信できます。

```bash
PORT=/dev/serial/by-id/usb-RX65N_Study_RX65N_CDC_Echo_0001-if00
stty -F "$PORT" raw -echo
timeout 3 cat "$PORT" &
sleep 1
echo "hello usb" > "$PORT"
wait
```

## templateから変えた所

| ファイル | 内容 |
| --- | --- |
| `third_party/tinyusb/` | TinyUSBのgitリポジトリ (変更なし) |
| `include/tusb_config.h` | TinyUSBの設定。FreeRTOS上で動かす |
| `src/usb_port.c`、`include/usb_port.h` | USBのクロック、端子、割り込み |
| `src/usb_descriptors.c` | PCへの自己紹介 (記述子) |
| `src/app.c`、`include/app_config.h` | `usb_task`とエコー処理。スイッチの処理は削除 |
| `src/vectors.c`、`Makefile` | USB割り込みの登録、TinyUSBのビルド |
| `scripts/hw.py`、`scripts/usbhost.py` | PC側からの認識と送受信の検証 |
| `tests/` | シミュレータの準備と期待値 |

USB割り込みの優先レベルは4 (`configMAX_SYSCALL_INTERRUPT_PRIORITY`) です。TinyUSBが割り込みの中でFreeRTOSのキューを使うため、これより上げると異常停止します。

## TinyUSBの取得

コミット`2d09fd9ba9179ce2ed3853a685d65bfbd35165a6`に固定しています。取得し直す場合:

```bash
git init -q third_party/tinyusb
cd third_party/tinyusb
git remote add origin https://github.com/hathach/tinyusb.git
git fetch --depth 1 origin 2d09fd9ba9179ce2ed3853a685d65bfbd35165a6
git checkout -q FETCH_HEAD
```
