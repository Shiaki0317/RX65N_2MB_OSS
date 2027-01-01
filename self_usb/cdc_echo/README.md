# USB仮想シリアルポート (自作ライブラリ、RTOSあり)

PCから送った文字が、そのまま返ります。[自作のUSBライブラリ](../README.md)を使う、最初のサンプルです。RTOSを使わない版は[self_usb_no_rtos/cdc_echo](../../self_usb_no_rtos/cdc_echo/README.md)です。

## 動作

| 見る所 | 正常な動作 |
| --- | --- |
| LED0 (緑) | 500msごとに点灯と消灯を繰り返す |
| LED1 (橙) | PCに認識されている間、点灯する |
| LED2 (赤) | PCがこの機器を休止させている間、点灯する |
| SW1 | 休止中に押すと、PCを起こす ([条件](#pcを休止から起こす)がある) |
| G1CUSB0のシリアル (115200bps) | `RX65N self-made USB (RTOS)`、`USB: mounted`、PCを起こすと`USB: wakeup`、抜くと`USB: unmounted` |
| PCの`lsusb` | `cafe:4011` (学習用の番号。製品には使えない) |

## 接続

[self_usbの説明](../README.md#接続)のとおりです。ジャンパは出荷時のまま (J7=2-3、J16=1-2) で、USB0_2をPCにつなぎます。

## コマンド

| 操作 | コマンド | 基板 |
| --- | --- | --- |
| ビルド | `make` | 不要 |
| ライブラリの検証 (PC用にビルドして動かす) | `make test-host` | 不要 |
| 起動と点滅の検証 (USB回路は再現されない) | `make test-sim` | 不要 |
| PCとのUSB通信まで含めた検証 | `make test-hw` | 必要 |
| PCの休止と復帰、PCを起こす機能、エンドポイントの停止 (STALL) の検証 | `make test-hw-ext` ([準備](#休止と停止の検証の準備)が必要) | 必要 |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) | 必要 |

`make run`、`make test-hw`、`make test-hw-ext`は、基板に入っているプログラムを書き換えます。初回は`make debugger`を実行してください。`make test-host`には、PC用の`gcc`が必要です。

`make run`の実行中に、別のターミナルで送受信できます。

```bash
PORT=$(ls /dev/serial/by-id/usb-RX65N_Study_RX65N_Self_USB*)
stty -F "$PORT" raw -echo
timeout 3 cat "$PORT" &
sleep 1
echo "hello usb" > "$PORT"
wait
```

### 休止と停止の検証の準備

`make test-hw-ext`は、PCのドライバを通さずに基板とやり取りします。そのための権限を、先に設定してください。

```bash
sudo scripts/install_udev_test.sh           # 設定する
sudo scripts/install_udev_test.sh remove    # 消す
```

対象は`cafe:4010`と`cafe:4011`だけで、2つの版に共通です。この間、2つの機器は、使わないと1秒で休止します。設定は、PCを再起動しても消えます。

### PCを休止から起こす

休止中にSW1を押すと、PCに「起きて」の信号を送ります (リモートウェイクアップ)。起こせるのは、PCが許可しているときだけです。Linuxは、ソフトがこの仮想シリアルポートを開いている間だけ許可します。

試すには、上の準備で自動の休止を有効にし、ポートを開いたままにします。1秒ほどでLED2が点灯したら、SW1を押してください。

```bash
sleep 60 < /dev/serial/by-id/usb-RX65N_Study_RX65N_Self_USB*
```

自分のプログラムからは、`usb_device_wakeup`を呼びます。休止中に`usb_cdc_write`で預けた文字は、PCが起きるまで届きません。急ぐときは、預けた後に呼んでください。

## アプリの作り

| タスク | 内容 |
| --- | --- |
| `usb_task` | `usb_cdc_read_wait`で届くまで待ち、読んだ分を`usb_cdc_write_wait`で返す |
| `state_task` | 接続の状態が変わるまで待ち、LED1、LED2、記録に出す |
| `wakeup_task` | 20msごとにSW1を見て、休止中に押されたらPCを起こす |
| `blink_task`、`log_task` | LED0の点滅、記録の送信 |

検証の結果は[試験結果](../doc/04_試験結果.md)、コードの説明は[実装解説](../doc/05_実装解説/cdc_echo.md)にあります。
