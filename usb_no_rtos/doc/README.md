# USB開発 (RTOSなし) ドキュメント

RSK+ RX65N-2MBを、RTOSを使わず、TinyUSBだけでUSB機器やUSBホストにするための資料です。[usb](../../usb/doc/README.md)フォルダの5つのサンプルと同じ動作を、1つのメインループで作り直しています。

初めて学ぶ人には、ステップごとに手順書、解説書、技術詳細、仕様書をまとめた[USBチュートリアル (RTOSなし)](../../usb_no_rtos_tutorial/README.md)があります。

| 文書 | 内容 | 読む場面 |
| --- | --- | --- |
| [01_解説書.md](01_解説書.md) | RTOSありとの違い、メインループの設計、守る決まり | 最初に読む。どちらの作り方を選ぶか迷ったとき |
| [02_手順書.md](02_手順書.md) | RTOSありの`cdc_echo`を、RTOSなしに移す手順 | 自分のプログラムを移すとき |
| [03_実施内容.md](03_実施内容.md) | 作ったもの、確認の結果、まだ確かめていないこと | 何を確かめたか知りたいとき |

USBの仕組み、ケーブルとジャンパ、PCに認識されないときの調べ方は、RTOSの有無に関係しません。[USBの解説書](../../usb/doc/01_解説書.md)と[USBの手順書](../../usb/doc/02_手順書.md#うまくいかないとき)を見てください。

使い方とコマンドは、各フォルダのREADMEにあります。

- [template](../template/README.md): 新しいプログラムを作るときのひな形 (USBなし)
- [cdc_echo](../cdc_echo/README.md): 送った文字がそのまま返る仮想シリアルポート
- [cdc_led](../cdc_led/README.md): PCから送った文字でLEDを操作する
- [hid_keyboard](../hid_keyboard/README.md): スイッチで文字を入力するキーボード
- [msc_ramdisk](../msc_ramdisk/README.md): 基板のRAMに保存するUSBメモリ
- [host_demo](../host_demo/README.md): 基板にキーボードやUSBメモリをつなぐ (ホスト)。ジャンパの変更が必要
