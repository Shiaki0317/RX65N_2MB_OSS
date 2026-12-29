# USB開発 ドキュメント

RSK+ RX65N-2MBを、TinyUSBとFreeRTOSを使ってUSB機器やUSBホストにするための資料です。

| 文書 | 内容 | 読む場面 |
| --- | --- | --- |
| [01_解説書.md](01_解説書.md) | USB、基板のコネクタ、TinyUSBの仕組み | 最初に1〜4章を読む。動きの理由を知りたいとき |
| [02_手順書.md](02_手順書.md) | 仮想シリアルポートを自分で作る手順、キーボードやホストへの進め方、うまくいかないときの対処 | 作るとき、PCに認識されないとき |
| [03_実施内容.md](03_実施内容.md) | 各フォルダで作ったもの、工夫した点、確認の結果 | これまでに何をしたか知りたいとき |

使い方とコマンドは、各フォルダのREADMEにあります。

- [cdc_echo](../cdc_echo/README.md): 送った文字がそのまま返る仮想シリアルポート
- [cdc_led](../cdc_led/README.md): PCから送った文字でLEDを操作する
- [hid_keyboard](../hid_keyboard/README.md): スイッチで文字を入力するキーボード
- [msc_ramdisk](../msc_ramdisk/README.md): 基板のRAMに保存するUSBメモリ
- [host_demo](../host_demo/README.md): 基板にキーボードやUSBメモリをつなぐ (ホスト)。ジャンパの変更が必要
