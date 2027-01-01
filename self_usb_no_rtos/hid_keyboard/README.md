# USBキーボード (自作ライブラリ、RTOSなし)

SW1で`a`の入力、SW2で1文字削除 (BackSpace)、SW3で改行ができるUSBキーボードです。[self_usb/hid_keyboard](../../self_usb/hid_keyboard/README.md)を、RTOSを使わずに作り直したものです。操作、表示、自動再接続、コマンドは同じです。PCの`lsusb`では`cafe:4014`と見えます。

> PCは、これを本物のキーボードとして扱います。文字は、**そのとき選んでいるウィンドウ**に入力されます。困ったらUSB0_2のケーブルを抜いてください。

## 処理の流れ

```text
app_loop (何度でも呼ばれる)
 ├ state_poll   接続の状態が変わったら、LED1と記録に出す
 ├ switch_poll  5msごとにスイッチを読み、変わっていれば送る。usb_watchで不調も見張る
 ├ blink_poll   500msごとにLED0を切り替える
 └ log_poll     記録を1文字ずつ送る
```

`usb_hid_send`は、前の情報をPCが受け取っていなければ、すぐfalseを返します。待たずに戻り、5ms後にもう一度試します。
