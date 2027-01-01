# USBメモリ (自作ライブラリ、RTOSなし)

RSK+ RX65N-2MBを、PCからUSBメモリとして見える機器にします。[self_usb/msc_ramdisk](../../self_usb/msc_ramdisk/README.md)を、RTOSを使わずに作り直したものです。動作、コマンド、注意は同じです。PCの`lsusb`では`cafe:4016`と見えます。

> **ファイルは基板のRAMに保存されます。リセットするか電源を切ると消えます。**

## 処理の流れ

```text
USB割り込み     PCの命令に答え、RAMディスクを読み書きする

app_loop (何度でも呼ばれる)
 ├ disk_poll   5msごとに、接続と取り出し、LED2、SW1を見る
 ├ blink_poll  500msごとにLED0を切り替える
 └ log_poll    記録を1文字ずつ送る
```

ディスクの読み書きは割り込みの中で終わるので、メインループが忙しくても、PCからの読み書きは止まりません。
