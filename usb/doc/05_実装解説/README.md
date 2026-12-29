# USBサンプルの実装解説

`usb`の5つのサンプルについて、**コードをどう変えたか**、**なぜそうしたか**、**どこを参考にしたか**をフォルダごとにまとめたものです。

| 資料 | 比べる元 | 主な変更 |
| --- | --- | --- |
| [cdc_echo.md](cdc_echo.md) | `template` | TinyUSBを加え、仮想シリアルポートにする |
| [cdc_led.md](cdc_led.md) | `cdc_echo` | 受け取った文字でLEDを操作する |
| [hid_keyboard.md](hid_keyboard.md) | `cdc_echo` | キーボードに変え、自動再接続を加える |
| [msc_ramdisk.md](msc_ramdisk.md) | `cdc_echo` | USBメモリに変え、RAMのディスクを加える |
| [host_demo.md](host_demo.md) | `cdc_echo` | デバイスからホストに変え、5Vの管理とFATの読み出しを加える |

最初に[cdc_echo.md](cdc_echo.md)を読んでください。残りの4つは`cdc_echo`からの違いだけを説明しています。

```text
template ─→ cdc_echo ─┬─→ cdc_led
                      ├─→ hid_keyboard
                      ├─→ msc_ramdisk
                      └─→ host_demo
```

## 読み方

- 行数は、2026-12-30時点のファイルを`diff`で比べた値です。READMEと、`third_party`の外部ソースは含みません。
- コードは説明に必要な所だけを抜き出しています。`/* 省略 */`は、間を省いた印です。
- 理由は、コードのコメント、これまでの資料、作業の記録に基づきます。記録がなく、コードから考えたものには「(推定)」と付けています。
- 確認の結果は[03_実施内容.md](../03_実施内容.md)と[04_試験結果.md](../04_試験結果.md)にあります。

自分で差分を見るには、`usb`フォルダで次のように実行します。

```sh
diff -u ../template/src/app.c cdc_echo/src/app.c    # templateとの差分
diff -u cdc_echo/src/app.c cdc_led/src/app.c        # cdc_echoとの差分
```

## 5つに共通する参考元

| 参考元 | 参考にしたこと |
| --- | --- |
| [template](../../../template/README.md) | 起動処理、FreeRTOS、LED、スイッチ、シリアル、検証の仕組み。ほぼそのまま使用 |
| [TinyUSB](https://github.com/hathach/tinyusb) | USBの処理本体。変更せずに使用。設定と使い方は、付属の例とソースを参考にした |
| 基板の回路図 R20UT3887EG0200 Rev.2.00 (4、7、18ページ) | コネクタ、ジャンパ、P14とP16の配線 |
| `include/iodefine.h` | レジスタの名前とビットの位置 |

TinyUSBは、どのサンプルもコミット`2d09fd9b`に固定しています。正式版0.21.0には、RX65NのUSB割り込みの扱いに足りない部分があるためです。各資料のリンクも、このコミットの内容を指します。

> **ハードウェアマニュアル (R01UH0590) のUSBの説明とは、まだ照合していません。** レジスタの値は、TinyUSBの設定、`iodefine.h`、実機の動作を根拠にしています。
