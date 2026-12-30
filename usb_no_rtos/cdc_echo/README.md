# USB仮想シリアルポート (TinyUSB、RTOSなし)

RSK+ RX65N-2MBを、PCから仮想シリアルポート (CDC) として見えるUSB機器にします。PCから送った文字が、そのまま返ります。[usb/cdc_echo](../../usb/cdc_echo/README.md)を、RTOSを使わずに作り直したものです。

LEDとシリアルの表示、PCからの見え方 (`cafe:4001`)、接続、ジャンパ (J7=2-3、J16=1-2)、送受信の試し方は、[usb/cdc_echo](../../usb/cdc_echo/README.md)と同じです。

> 2026-12-30に、実機で`make test-hw`に合格しました ([実施内容](../doc/03_実施内容.md))。

## コマンド

| 操作 | コマンド | 基板 |
| --- | --- | --- |
| ビルド | `make` | 不要 |
| 起動と点滅の検証 (USB回路は再現されない) | `make test-sim` | 不要 |
| PCとのUSB通信まで含めた検証 | `make test-hw` | 必要 |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) | 必要 |

`make run`と`make test-hw`は、基板に入っているプログラムを書き換えます。初回は`make debugger`を実行してください。

## 処理の流れ

```text
app_loop (何度でも呼ばれる)
 ├ tud_task    USBの出来事があれば処理し、tud_cdc_rx_cbなどを呼ぶ
 ├ blink_poll  500msごとにLED0を切り替える
 └ log_poll    記録を1文字ずつG1CUSB0へ送る
```

## usb/cdc_echoから変えた所

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | 3つのタスクを`_poll`関数と`app_loop`に変更。`echo`と`_cb`関数は同じ |
| `src/usb_port.c` | 割り込みの優先レベルの理由、`tusb_time_millis_api` (TinyUSBに時刻を教える) を追加 |
| `include/tusb_config.h` | `CFG_TUSB_OS`を`OPT_OS_NONE`に変更 |
| `src/log.c`、`include/log.h` | 新規。シリアルへの記録 |
| `src/main.c`、`src/board.c`、`src/vectors.c` | メインループ、1msの時計 |
| `include/app_config.h` | タスクの優先度を削除、`LOG_BUFFER_BYTES`を追加 |
| `scripts/`、`tests/` | カーネルの検査を、時計とスタックの検査に変更 |
| `include/FreeRTOSConfig.h`、`third_party/` | 削除 |

`src/usb_descriptors.c`は同じです。移す手順は[手順書](../doc/02_手順書.md)、考え方は[解説書](../doc/01_解説書.md)にあります。

TinyUSBは、`usb/third_party/tinyusb/`のソースを`usb`のプロジェクトと共有しています。`usb`フォルダを消すとビルドできません。
