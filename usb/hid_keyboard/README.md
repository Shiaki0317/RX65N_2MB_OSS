# USBキーボード (TinyUSB + template)

SW1を押すと、PCに`a`が入力されるUSBキーボードです。[cdc_echo](../cdc_echo/README.md)をコピーし、機器の種類 (クラス) をCDCからHIDに変えたものです。接続、ジャンパ、TinyUSBの版は`cdc_echo`と同じです。

> PCは、これを本物のキーボードとして扱います。文字は、**そのとき選んでいるウィンドウ**に入力されます。困ったらUSB0_2のケーブルを抜いてください。

## 動作

| 操作、見る所 | 動作 |
| --- | --- |
| SW1を短く押す | `a`が1文字入力される |
| SW1を押し続ける | 普通のキーボードと同じように、PC側の設定に従って文字が繰り返される |
| LED0 (緑) / LED1 (橙) | 動作中に点滅 / PCに認識されている間、点灯 |
| G1CUSB0のシリアル | PCがキーの情報を受け取るたびに`KEY: down`、`KEY: up` |
| PCの`lsusb` | `cafe:4002` |

日本語入力がオンの場合は、`あ`のように表示されます。

入力するキーは、`include/app_config.h`の`KEY_SW1`で変えられます (例: `HID_KEY_ENTER`)。

## コマンド

`make` / `make test-sim` / `make run`の使い方は`cdc_echo`と同じです。

`make test-hw`は、SW1の端子をマイコン自身でLowにして「押した」状態を作ります。送るキーはPCが無視するコード (0x01) に差し替えるので、**検証中に文字は入力されません**。文字が実際に入力されることは、`make run`でSW1を押して確かめます。検証中はSW1を押さないでください。

## cdc_echoから変えた所

| ファイル | 内容 |
| --- | --- |
| `include/tusb_config.h` | `CFG_TUD_CDC`を`CFG_TUD_HID`に変更 |
| `src/usb_descriptors.c` | HIDの記述子、キーの情報の形 (レポート記述子)、`idProduct` |
| `src/app.c` | エコーをなくし、`switch_task` (SW1を読んでキーの情報を送る) を追加 |
| `include/app_config.h` | キーとスイッチの設定、タスクの優先度 |
| `Makefile` | `TARGET`、`hid_device.c` |
| `scripts/hw.py`、`scripts/usbhost.py`、`tests/sim.expected` | 検証の内容 |

## 文字が止まらなくなるのを防ぐ仕組み

キーボードは、「押した」と「離した」を別々に送ります。「離した」が届かないと、PCは押し続けていると判断し、文字を入力し続けます。`switch_task`は、PCに最後に伝えた状態を覚えておき、今のスイッチの状態と違えば、送れるまで5msごとに試します。
