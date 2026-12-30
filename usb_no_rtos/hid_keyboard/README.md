# USBキーボード (TinyUSB、RTOSなし)

SW1で`a`の入力、SW2で1文字削除 (BackSpace)、SW3で改行ができるUSBキーボードです。[usb/hid_keyboard](../../usb/hid_keyboard/README.md)を、RTOSを使わずに作り直したものです。操作、表示、自動再接続の動作は[usb/hid_keyboard](../../usb/hid_keyboard/README.md)と同じです。

> PCは、これを本物のキーボードとして扱います。文字は、**そのとき選んでいるウィンドウ**に入力されます。困ったらUSB0_2のケーブルを抜いてください。
>
> 2026-12-30に、実機で`make test-hw`に合格しました ([実施内容](../doc/03_実施内容.md))。

コマンド、接続、ジャンパは[cdc_echo](../cdc_echo/README.md)と同じです。`make test-hw`では、PCが無視するコードに差し替えて送るので、文字は入力されません。検証中はスイッチを押さないでください。

## 処理の流れ

```text
app_loop (何度でも呼ばれる)
 ├ tud_task     PCがキーの情報を受け取ると、tud_hid_report_complete_cbを呼ぶ
 ├ switch_poll  5msごとにスイッチを読み、変わっていれば送る。usb_watchで不調も見張る
 ├ blink_poll   500msごとにLED0を切り替える
 └ log_poll     記録を1文字ずつ送る
```

## usb/hid_keyboardから変えた所

`cdc_echo`と共通の変更は、[cdc_echoのREADME](../cdc_echo/README.md#usbcdc_echoから変えた所)にあります。

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | `switch_task`を`switch_poll`に変更。状態を`static`変数で覚える。`send_keys`と`usb_watch`は同じ |
| `src/usb_port.c` | つなぎ直しの間の排他を、`taskENTER_CRITICAL`から`board_irq_disable`に変更 |

`switch_poll`は、送れないときに待ちません。待つと`tud_task`が呼ばれず、いつまでも送れるようになりません。すぐ戻り、5ms後にもう一度試します。
