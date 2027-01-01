# 自作USBライブラリ (RTOSなし)

USBのライブラリを、TinyUSBを使わずに一から書いたものです。自分で一から書いて学びたい人には、[チュートリアル](../self_usb_no_rtos_tutorial/README.md)があります。RSK+ RX65N-2MBが、PCから仮想シリアルポート (CDC) として見え、送った文字がそのまま返ります。FreeRTOSを使う版は[self_usb](../self_usb/README.md)です。

ライブラリの仕組み、関数の一覧、対応していないこと、検証の結果は、[self_usbの説明](../self_usb/README.md)にまとめています。ここには、RTOSなしで違う所だけを書きます。

## 動作

| 見る所 | 正常な動作 |
| --- | --- |
| LED0 (緑) | 500msごとに点灯と消灯を繰り返す |
| LED1 (橙) | PCに認識されている間、点灯する |
| LED2 (赤) | PCがこの機器を休止させている間、点灯する |
| SW1 | 休止中に押すと、PCを起こす ([条件](../self_usb/README.md#pcを休止から起こす)がある) |
| G1CUSB0のシリアル (115200bps) | `RX65N self-made USB (no RTOS)`、`USB: mounted`、PCを起こすと`USB: wakeup`、抜くと`USB: unmounted` |
| PCの`lsusb` | `cafe:4010` (学習用の番号。製品には使えない) |

接続とジャンパ (J7=2-3、J16=1-2)、コマンドは[self_usb](../self_usb/README.md#接続)と同じです。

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

## RTOSありとの違い

| 項目 | RTOSなし | RTOSあり |
| --- | --- | --- |
| 違いを閉じ込めたファイル | `lib/usb_bare.c` | `lib/usb_rtos.c`、`lib/usb_rtos.h` |
| 割り込みを待たせる方法 | 割り込みをすべて禁止し、元に戻す | `taskENTER_CRITICAL` |
| 出来事の伝え方 | 伝えない。毎周、自分で見る | セマフォで、待っているタスクを起こす |
| データの読み方 | `usb_cdc_read` (なければ0を返す) | `usb_cdc_read_wait` (届くまで待つ) |

`lib/`のほかのファイルは、2つの版で同じ内容です。片方を直したら、もう片方にもコピーしてください。
