# startup.S

[目次](README.md)

`src/startup.S`は、リセットの直後に動き、C言語の`main`を呼べる状態を作ります。命令は14プロジェクトすべてで同じです。

`main`は、スタックが使え、変数に初期値が入っていることを前提にしています。リセットの直後は、どちらも整っていません。

## 1. ここへ来るまで

1. CPUが`0xFFFFFFFC`の4バイトを読み、その番地へ進む
2. そこには`src/vectors.c`の`exception_vectors[31]`、つまり`reset_handler`の番地がある
3. [リンカスクリプト](02_リンカスクリプト.md)が`_reset_handler`をROMの先頭`0xFFE00000`に置いている

Cの`reset_handler`は、アセンブラでは先頭に`_`を付けて`_reset_handler`と書きます。

ここまでの流れの根拠と確かめ方は、[起動時に参照する番地](06_起動番地.md)にあります。

## 2. 処理の内容

| 行 | 命令 | 内容 |
| --- | --- | --- |
| 2〜5 | `.section .text.reset`など | 置き場所の名前と、他のファイルから使える名前を決める |
| 6 | `mvtc #__ustack_top, usp` | `main`用スタックの上端を設定 |
| 7 | `mvtc #__istack_top, isp` | 割り込み用スタックの上端を設定 |
| 8 | `mvtc #_exception_vectors, extb` | 例外 (未定義命令など) の表の場所を設定 |
| 9 | `mvtc #_interrupt_vectors, intb` | 割り込み (タイマなど) の表の場所を設定 |
| 10 | `mvtc #0x100, fpsw` | 小数の計算を設定。最も近い値に丸め、極端に小さい数は0として扱う |
| 12〜15 | `smovf` | `.data`の初期値をROMからRAMへ写す |
| 17〜20 | `sstr.b` | `.bss`を0で埋める |
| 22 | `setpsw u` | 使うスタックを、割り込み用から`main`用へ切り替える |
| 23〜24 | `jsr r7` | `main`を呼ぶ |
| 25 | `1: bra 1b` | `main`から戻ったら、ここで回り続ける |

- スタックは番地の小さい方へ伸びるので、上端を設定します。
- リセット直後のINTBの値は決まっていません。設定する前に割り込みを許可すると、どこへ進むか分かりません。
- `smovf`と`sstr.b`は、使うレジスタが決まっています。大きさが0なら何もしません。

| 命令 | R1 | R2 | R3 |
| --- | --- | --- | --- |
| `smovf` | コピー先 | コピー元 | バイト数 |
| `sstr.b` | 埋める場所 | 埋める値 | バイト数 |

## 3. 割り込みを許可する場所

`startup.S`は、割り込みを禁止したまま`main`を呼びます。許可する場所だけが、プロジェクトによって違います。

| プロジェクト | 許可する場所 |
| --- | --- |
| `demo` | `board_init`の最後 |
| `rtos`、`template`、`usb` | 最初のタスクが始まるとき (FreeRTOSが行う) |
| `usb_no_rtos` | `main`の中。`app_init`の後の`board_irq_enable` |

## 4. うまく動いたかの確かめ方

`main`は最初に、初期値のある変数`g_boot_magic`が`0x52583635`かを調べます。違えば`.data`のコピーに失敗しているので、そこで止まります。`main`の流れは[main.c](09_main.md)にあります。

| 止まった場所 | 疑う所 |
| --- | --- |
| `main`の最初の`while` | リンカスクリプトか`startup.S`の変更 |
| `default_handler` | 登録していない割り込みか例外。[調べ方](07_vectors.md#7-default_handlerで止まったとき) |
| `startup.S`の最後の`bra` | `main`から戻っている |

## 5. 変更するとき

普段は変更しません。スタックの大きさや変数の数が変わっても、番地はリンカスクリプトから受け取るので、そのまま使えます。

拡張RAM (`.ram2`) は初期化しません。全体を0で埋めたいときは、`main`か`app_init`で行う方が、`startup.S`を直すより安全です。

## 6. 参考にした資料

RX Family RXv2 Instruction Set Architecture [User's Manual: Software](https://www.renesas.com/en/document/mas/rx-family-rxv2-instruction-set-architecture-users-manual-software) Rev.1.00 (R01US0071EJ0100) と照合しました。

| ページ | 内容 |
| --- | --- |
| 16 | ISP、USP、INTB、PC |
| 17〜18 | PSW (UビットとIビット) |
| 20〜21 | FPSW |
| 22、32 | EXTB、例外の表 |
| 185、190、192 | `SETPSW`、`SMOVF`、`SSTR` |

リセット直後のレジスタの値、かかる時間、`main`より後の流れは、[起動処理の解説](../template/doc/起動処理の解説.md)にあります。
