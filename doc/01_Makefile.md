# Makefile

[目次](README.md)

`Makefile`は、ソースから`.elf`と`.mot`を作り、検証や書き込みのスクリプトを呼び出します。各プロジェクトのフォルダで`make`を実行します。

## 1. コマンド

| コマンド | 内容 | 基板 |
| --- | --- | --- |
| `make` | ビルドする | 不要 |
| `make clean` | `build`フォルダを消す | 不要 |
| `make test-sim` | シミュレータの動きを、期待値と比べる | 不要 |
| `make sim` | シミュレータの動きを時系列で表示する (`demo`と`rtos`にはない) | 不要 |
| `make sim-accept` | 今の動きを新しい期待値にする (`demo`と`rtos`にはない) | 不要 |
| `make debugger` | GDBサーバーを`tools/`へ展開する。プロジェクトごとに1回 | 不要 |
| `make flash` | 書き込むだけ | 必要 |
| `make run` | 書き込み、`Ctrl+C`まで動かす | 必要 |
| `make test-hw` | 書き込み、実機を自動で検証する | 必要 |

`flash`、`run`、`test-hw`は、**基板のプログラムを書き換えます。** スクリプトの中身は[05_デバッグ用スクリプト.md](05_デバッグ用スクリプト.md)にあります。

## 2. ビルドの流れ

```text
src/board.c   ─gcc -c→ build/board.c.o   ┐
src/startup.S ─gcc -c→ build/startup.S.o ┼─gcc + r5f565ne.ld→ 〜.elf ─objcopy→ 〜.mot
FreeRTOS、TinyUSB (使うものだけ)         ┘                      │
                                                              └→ size (使用量を表示)
```

| できるファイル | 内容 | 使う所 |
| --- | --- | --- |
| `.elf` | プログラム、番地、変数名、行番号 | 書き込み、デバッグ、シミュレータ |
| `.mot` | 番地と中身だけの文字のファイル (S-record) | 他の書き込みソフトへ渡すとき |
| `.map` | 何がどの番地に置かれたかの一覧 | 番地や使用量を調べるとき |
| `.d` | どのヘッダーを使ったかの記録 | 作り直す範囲を`make`が決めるため |

## 3. 主な変数

| 変数 | 内容 |
| --- | --- |
| `TARGET` | できるファイルの名前 |
| `RX_GCC_DIR` | コンパイラの場所 |
| `SRCS`、`OBJS` | コンパイルするソースと、できる`.o` |
| `OPT` | 最適化の指定。初めは`-Og` |
| `CFLAGS`、`LDFLAGS` | コンパイルとリンクの指定 |

コンパイラが別の場所にあるときは、`Makefile`を直さず、同じフォルダに`local.mk`を作ります。gitの対象外なので、他の人には影響しません。

```make
RX_GCC_DIR := /path/to/rx-elf
```

## 4. コンパイルとリンクの指定

| 指定 | 意味 |
| --- | --- |
| `-misa=v2` | RX65NのCPU (RXv2) の命令を使う |
| `-mlittle-endian-data` | 複数バイトの値を、下の桁から並べる |
| `-Og`、`-g3` | デバッグしやすい最適化と、詳しいデバッグ情報 |
| `-std=gnu11` | C11にGCCの拡張を加えた文法 |
| `-ffunction-sections`、`-fdata-sections` | 関数と変数を、1つずつ別の区画に入れる |
| `-Wall`、`-Wextra` | 警告を多めに出す |
| `-Werror=implicit-function-declaration` | 宣言のない関数を呼んだら、エラーにする |
| `-MMD`、`-MP` | 使ったヘッダーを`.d`に記録する |
| `-nostartfiles` | 標準の起動処理を使わない。[startup.S](03_startup.md)を使うため |
| `-T linker/r5f565ne.ld` | 番地を決める[リンカスクリプト](02_リンカスクリプト.md) |
| `-Wl,--gc-sections` | どこからも使われない区画を捨てる |
| `-Wl,-Map,〜` | `.map`を作る |
| `-Wl,--print-memory-usage` | メモリの使用量を表示する |

## 5. プロジェクトによる違い

| プロジェクト | `src/`のほかにビルドするもの |
| --- | --- |
| `demo`、`usb_no_rtos/template` | なし |
| `rtos`、`template` | FreeRTOS (`KERNEL`、`PORT`) |
| `usb`の5つ | FreeRTOS、TinyUSB (`TUSB`、`TUSB_SRCS`) |
| `usb_no_rtos`の5つ | TinyUSB |

TinyUSBは`usb/third_party/tinyusb`を相対パスで参照します。USBのプロジェクトを別の深さのフォルダへ写すと、ビルドできません。`usb`か`usb_no_rtos`の直下に作ってください。

## 6. 変更するとき

- **自分のソースを増やす:** `src/`に`.c`か`.S`を置くだけです。`Makefile`は変えません。
- **FreeRTOSと同じ名前を付けない:** `queue.c`、`list.c`、`tasks.c`などを`src/`に作ると、FreeRTOS側の代わりに使われ、ビルドできません。
- **TinyUSBのファイルを足す:** 自動では拾わないので、`TUSB_SRCS`に書き加えます。
- **`OPT`を変える:** 指定の変化は検出されないので、先に`make clean`を行います。

  ```bash
  make clean
  make OPT=-O2
  ```

`Makefile`を保存したときは全部、ヘッダーを変えたときはそれを使う`.c`だけ、リンカスクリプトを変えたときはリンクだけが、自動でやり直されます。
