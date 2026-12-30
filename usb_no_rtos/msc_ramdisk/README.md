# USBメモリ (TinyUSB、RTOSなし)

RSK+ RX65N-2MBを、PCからUSBメモリとして見える機器にします。[usb/msc_ramdisk](../../usb/msc_ramdisk/README.md)を、RTOSを使わずに作り直したものです。大きさ、表示、取り出しと入れ直しの操作は[usb/msc_ramdisk](../../usb/msc_ramdisk/README.md)と同じです。

> **ファイルは基板のRAMに保存されます。リセットするか電源を切ると消え、README.TXTだけの状態に戻ります。** 大切なファイルの保存には使わないでください。
>
> 2026-12-30に、実機で`make test-hw`に合格しました ([実施内容](../doc/03_実施内容.md))。

コマンド、接続、ジャンパは[cdc_echo](../cdc_echo/README.md)と同じです。`make test-hw`に必要なソフトと注意は[usb/msc_ramdisk](../../usb/msc_ramdisk/README.md#コマンド)にあります。

## 処理の流れ

```text
app_loop (何度でも呼ばれる)
 ├ tud_task     PCの要求に答える。tud_msc_read10_cbなどが、RAMを読み書きする
 ├ access_poll  最後の読み書きから100ms過ぎたら、LED2を消す
 ├ switch_poll  SW1が押されたら、取り出したディスクを入れ直す
 ├ blink_poll   500msごとにLED0を切り替える
 └ log_poll     記録を1文字ずつ送る
```

## usb/msc_ramdiskから変えた所

`cdc_echo`と共通の変更は、[cdc_echoのREADME](../cdc_echo/README.md#usbcdc_echoから変えた所)にあります。

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | 通知を待つ`access_task`を、時刻を見る`access_poll`に変更。`switch_task`を`switch_poll`に変更 |
| `src/disk.c`、`include/disk.h` | 同じ |

> PCにつないだまま、基板のプログラムからディスクの中身を変えないでください。PCは自分が覚えている内容を正しいと考えるため、食い違ってファイルが壊れます。
