# 自作USBライブラリ (RTOSなし)

USBのライブラリを、TinyUSBを使わずに一から書いたものと、それを使う5つのサンプルです。RTOSを使わず、1つのメインループで動きます。FreeRTOSを使う版は[self_usb](../self_usb/README.md)です。

自分で一から書いて学びたい人には、[チュートリアル](../self_usb_no_rtos_tutorial/README.md)があります。

## サンプル

| フォルダ | 内容 | PCから見える番号 |
| --- | --- | --- |
| [cdc_echo](cdc_echo/README.md) | 仮想シリアルポート。送った文字がそのまま返る。休止中のPCを起こすこともできる | `cafe:4010` |
| [cdc_led](cdc_led/README.md) | PCから送った文字でLEDを操作する | `cafe:4012` |
| [hid_keyboard](hid_keyboard/README.md) | スイッチを押すと文字が入力されるキーボード | `cafe:4014` |
| [msc_ramdisk](msc_ramdisk/README.md) | 基板のRAMに保存するUSBメモリ | `cafe:4016` |
| [host_demo](host_demo/README.md) | 基板にキーボードやUSBメモリをつなぐ (ホスト)。**ジャンパの変更が必要** | - |

接続、始め方、対応していないことは、[self_usbの説明](../self_usb/README.md#接続)と同じです。

## 資料

| 文書 | 内容 |
| --- | --- |
| [01_解説書.md](doc/01_解説書.md) | RTOSありとの違い、メインループで守ること |
| [02_手順書.md](doc/02_手順書.md) | RTOSありのプログラムを、RTOSなしに移す手順 |
| [03_実施内容.md](doc/03_実施内容.md) | 作ったもの、確認の結果 |

ライブラリの仕組みは、RTOSの有無に関係しません。[self_usbの解説書](../self_usb/doc/01_解説書.md)を見てください。

## ライブラリのファイル

`lib/`の中で、RTOSありと違うのは次のファイルだけです。

| | RTOSなし | RTOSあり |
| --- | --- | --- |
| デバイス | `usb_bare.c` | `usb_rtos.c`、`usb_rtos.h` |
| ホスト | `usb_bare.c` (同じもの) | `usb_host_rtos.c`、`usb_host_rtos.h` |

ほかのファイルは、2つの版で同じ内容です。**片方を直したら、もう片方にもコピーしてください。**
