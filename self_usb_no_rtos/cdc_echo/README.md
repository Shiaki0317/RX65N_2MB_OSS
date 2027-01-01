# USB仮想シリアルポート (自作ライブラリ、RTOSなし)

PCから送った文字が、そのまま返ります。[self_usb/cdc_echo](../../self_usb/cdc_echo/README.md)を、RTOSを使わずに作り直したものです。

## 動作

| 見る所 | 正常な動作 |
| --- | --- |
| LED0 (緑) | 500msごとに点灯と消灯を繰り返す |
| LED1 (橙) | PCに認識されている間、点灯する |
| LED2 (赤) | PCがこの機器を休止させている間、点灯する |
| SW1 | 休止中に押すと、PCを起こす ([条件](../../self_usb/cdc_echo/README.md#pcを休止から起こす)がある) |
| G1CUSB0のシリアル (115200bps) | `RX65N self-made USB (no RTOS)`、`USB: mounted`、PCを起こすと`USB: wakeup`、抜くと`USB: unmounted` |
| PCの`lsusb` | `cafe:4010` (学習用の番号。製品には使えない) |

接続とジャンパ (J7=2-3、J16=1-2) は[self_usb](../../self_usb/README.md#接続)、コマンドは[self_usb/cdc_echo](../../self_usb/cdc_echo/README.md#コマンド)と同じです。

## 処理の流れ

```text
USB割り込み                       PCの要求に答え、パケットとバッファの間でデータを移す

app_loop (何度でも呼ばれる)
 ├ echo_poll   届いた分を読み、送信の空きに入る分だけ返す
 ├ state_poll  接続の状態が変わったら、LED1、LED2と記録に出す
 ├ wakeup_poll 休止中にSW1が押されたら、PCを起こす
 ├ blink_poll  500msごとにLED0を切り替える
 └ log_poll    記録を1文字ずつG1CUSB0へ送る
```

PCの要求には割り込みの中で答えるので、TinyUSBの`tud_task`のように、メインループから呼び続ける関数はありません。ただし、`app_loop`の中で待つと、エコーと点滅は止まります。

検証の結果は[実施内容](../doc/03_実施内容.md)にあります。
