# vectors.c

[目次](README.md)

`src/vectors.c`は、**何かが起きたときに、CPUがどの関数へ進むか**を並べた表 (ベクタ表) を作ります。表の1要素は4バイトで、関数の番地が入ります。

表を読むのはCPUです。`main`などのプログラムから呼び出すことはありません。

## 1. 2つの表

| | 例外の表 `exception_vectors` | 割り込みの表 `interrupt_vectors` |
| --- | --- | --- |
| きっかけ | リセット、未定義命令などの異常、NMI (禁止できない割り込み) | タイマやUSBなどの割り込み、`INT`命令、`BRK`命令 |
| 要素数 | 32 (128バイト) | 256 (1024バイト) |
| 場所を示すレジスタ | EXTB。リセットだけは`0xFFFFFFFC`で固定 | INTB |
| 番地 | `0xFFFFFF80` (全プロジェクト同じ) | `0xFFE0041C` (`demo`の場合。プロジェクトごとに違う) |
| 区画名 | `.exvectors` | `.rvectors` |

EXTBとINTBは、[startup.S](03_startup.md)が設定します。番地は[リンカスクリプト](02_リンカスクリプト.md)が決めます。

例外や割り込みが起きると、CPUは次のように動きます。

1. PSW (CPUの状態) とPC (実行していた番地) を、割り込み用スタックに保存する
2. 割り込みを禁止し、使うスタックを割り込み用に切り替える
3. 「表の先頭 + 番号 × 4」の番地から4バイトを読み、そこへ進む

例えば28番は、`demo`では`0xFFE0041C + 28 × 4 = 0xFFE0048C`を読みます。リセットだけは、何も保存しません。

## 2. プロジェクトごとの違い

例外の表の書き方は、14プロジェクトすべてで同じです。違うのは、割り込みの表に登録した関数と、`default_handler`の中身です。

| プロジェクト | 27番 (SWINT) | 28番 (CMT0) | 185番 (USB0) | `default_handler` |
| --- | --- | --- | --- | --- |
| `demo` | - | `cmt0_cmi0_isr` | - | その場で止まる |
| `rtos`、`template` | `vSoftwareInterruptISR` | `vTickISR` | - | その場で止まる |
| `usb`の5つ | `vSoftwareInterruptISR` | `vTickISR` | `usb0_usbi0_isr` | その場で止まる |
| `usb_no_rtos/template` | - | `cmt0_cmi0_isr` | - | `app_fault`を呼ぶ |
| `usb_no_rtos`のUSBの5つ | - | `cmt0_cmi0_isr` | `usb0_usbi0_isr` | `app_fault`を呼ぶ |

「-」と、表にない番号は、すべて`default_handler`です。

| 関数 | 書いてある場所 | 役割 |
| --- | --- | --- |
| `cmt0_cmi0_isr` | `src/board.c` | 1msごとに時刻を進める |
| `vTickISR` | FreeRTOSの`port.c` | 1msごとにFreeRTOSの時刻を進める |
| `vSoftwareInterruptISR` | FreeRTOSの`port.c` | タスクを切り替える |
| `usb0_usbi0_isr` | `src/usb_port.c` | USBの割り込みをTinyUSBへ渡す |

**FreeRTOSを使うプロジェクトでは、27番と28番を変えないでください。** タスクの切り替えと時刻が止まります。

## 3. コードの説明

例は`demo`です。

### 3.1 関数の宣言

```c
typedef void (*vector_t)(void);

extern void reset_handler(void);
extern void cmt0_cmi0_isr(void);
```

`vector_t`は「引数も戻り値もない関数の番地」を表す型です。`extern`は、他のファイルにある関数を表に書くための宣言です。`reset_handler`は`startup.S`にあります。

### 3.2 default_handler

```c
void __attribute__((interrupt)) default_handler(void)
{
    for (;;) { }
}
```

登録していない例外や割り込みが起きると、ここで止まります。誤動作を続けさせず、デバッガで気付けるようにするためです。割り込み禁止のまま止まるので、時刻も進みません。

`usb_no_rtos`では`for`の代わりに`app_fault("unexpected interrupt", 0)`を呼びます。止まるのは同じで、理由が変数`g_fault_what`に残ります。

`__attribute__((interrupt))`は、割り込み用の関数だとコンパイラに伝える指定です。

| | 普通の関数 | `interrupt`を付けた関数 |
| --- | --- | --- |
| 使うレジスタ | 一部は保存しない | 使うものをすべて保存し、終わるときに戻す |
| 戻る命令 | `RTS` | `RTE`。保存したPCとPSWを戻す |

### 3.3 例外の表

```c
#define ERASED ((vector_t)0xFFFFFFFFu)

const vector_t exception_vectors[32] __attribute__((section(".exvectors"), used)) = {
    [0 ... 19] = ERASED,
    [20] = default_handler,     /* 特権命令 */
    ...
    [31] = reset_handler,
};
```

| 番号 | 番地 | きっかけ | 進む先 |
| --- | --- | --- | --- |
| 20 | `0xFFFFFFD0` | 特権命令例外 | `default_handler` |
| 21 | `0xFFFFFFD4` | アクセス例外 | `default_handler` |
| 23 | `0xFFFFFFDC` | 未定義命令例外 | `default_handler` |
| 25 | `0xFFFFFFE4` | 浮動小数点例外 | `default_handler` |
| 30 | `0xFFFFFFF8` | NMI | `default_handler` |
| 31 | `0xFFFFFFFC` | リセット | `reset_handler` |
| その他 | | 予約 | `ERASED` |

`ERASED`の`0xFFFFFFFF`は、消去した直後のROMと同じ値です。31番の働きは、[起動時に参照する番地](06_起動番地.md)で説明しています。

| 書き方 | 意味 |
| --- | --- |
| `const` | 変更しないので、ROMに置ける |
| `section(".exvectors")` | リンカスクリプトが番地を決められるよう、専用の区画に入れる |
| `used` | 使われていないように見えても、コンパイラに消させない |
| `[20] = ...` | 20番の要素に入れる |
| `[0 ... 19] = ...` | 0〜19番にまとめて入れる (GCCの拡張機能) |

### 3.4 割り込みの表

```c
const vector_t interrupt_vectors[256] __attribute__((section(".rvectors"), used)) = {
    [0 ... 27] = default_handler,
    [28] = cmt0_cmi0_isr,       /* CMT0 CMI0 */
    [29 ... 255] = default_handler,
};
```

番号の決まり方は、割り込みによって違います。

| 種類 | 番号の決まり方 | 例 |
| --- | --- | --- |
| 番号が固定のもの | マイコンが決めている | SWINT = 27、CMT0 = 28、CMT1 = 29 |
| 選択型割り込み | プログラムがレジスタで割り当てる | USB0 = 185 |

固定の番号は、ハードウェアマニュアルの表15.5か、`include/iodefine.h`の`VECT_`で始まる名前で調べます。

USB0を185番にしているのは、`src/usb_port.c`の次の行です。62はUSB0の割り込みを表す要因番号です。

```c
ICU.SLIBR185.BYTE = SLI_USB0_USBI0; /* 62 */
```

**この行と`vectors.c`の番号は、必ずそろえます。** TinyUSBのRX65N用の処理も185番を使うので、`usb_port.c`と`vectors.c`だけを別の番号に変えることはできません。

## 4. 割り込みを追加する

CMT1タイマ (29番) を`demo`に加える例です。

1. `src/board.c`に、割り込みの処理を書く

   ```c
   volatile uint32_t g_count;

   void __attribute__((interrupt)) cmt1_isr(void)
   {
       g_count++;
   }
   ```

2. `src/vectors.c`に宣言を足し、範囲を分けて29番に登録する

   ```c
   extern void cmt1_isr(void);
   ```

   ```c
       [29] = cmt1_isr,
       [30 ... 255] = default_handler,
   ```

3. タイマを設定し、割り込みを許可する。[board.cの5.2](08_board.md#52-部品やタイマを加える)に、CMT1の設定例がある

割り込みが発生するには、表への登録のほかに、次の設定がすべて必要です。

| 設定 | 意味 |
| --- | --- |
| 周辺回路の許可ビット (CMTなら`CMCR`) | 周辺回路が割り込みを要求する |
| `IEN(CMT1, CMI1) = 1` | 要求をCPUへ伝える |
| `IPR(CMT1, CMI1)` | 優先レベル。1〜15で、大きいほど優先。0では受け付けない |
| CPUの割り込み許可 | [startup.Sの3章](03_startup.md#3-割り込みを許可する場所) |

FreeRTOSの関数を割り込みの中で呼ぶときは、名前が`FromISR`で終わるものを使い、優先レベルを4以下にします。詳しくは[タスク追加手順](../rtos/doc/04_タスク追加手順.md#割り込みを追加するとき)にあります。

## 5. 間違えたときに起きること

`demo`の複製でビルドし、確かめました。**ビルドが成功しても、正しいとは限りません。**

| 間違い | ビルド | 結果 |
| --- | --- | --- |
| 登録を忘れる | 成功 | 最初の割り込みで`default_handler`に入る |
| `[29 ... 255]`を分けずに、その後に`[29]`を足す | 警告 `initialized field overwritten` | 後に書いた`[29]`が有効になる |
| `[29 ... 255]`の前に`[29]`を足す | 同じ警告 | `[29]`は`default_handler`で上書きされ、登録されない |
| 範囲を書き忘れる | 成功 | その番号は0になる。割り込みが起きると0番地へ進み、暴走する (推定) |
| `interrupt`を付け忘れる | 成功 | `RTS`で戻るコードになり、PSWが戻らず、正しい場所へ戻れない (推定) |
| 例外の表が32個でない | エラー `exception vector table must be 128 bytes` | - |

## 6. 自分で確かめる

ビルドの後、割り込みの表の中身を表示します。例は`demo`の28番です。

```bash
GCC=~/.local/share/renesas/e2_studio/toolchains/gcc-14.2.0.202511-GNURX-ELF/gcc_14.2.0.202511_rx_elf/bin
"$GCC/rx-elf-gdb" -batch -ex 'p interrupt_vectors[28]' -ex 'p exception_vectors[31]' build/rsk_rx65n_demo.elf
```

```text
$1 = (const vector_t) 0xffe002b0 <cmt0_cmi0_isr>
$2 = (const vector_t) 0xffe00000 <_reset_handler>
```

`make test-sim`は割り込みを擬似的に起こすので、番号の間違いをすべて見つけられるわけではありません。割り込みを足したら、基板でも確かめてください。

## 7. default_handlerで止まったとき

デバッガで一時停止して調べます。VS Codeのデバッグコンソールでは、先頭に`-exec`と空白を付けます。

### 7.1 demoと、FreeRTOSを使うプロジェクト

```text
x/2xw $isp
info line *(*(unsigned int *)$isp)
```

1行目は、保存されたPCとPSWを順に表示します。2行目は、そのPCがソースのどの行かを表示します。

### 7.2 usb_no_rtos

`default_handler`が`app_fault`を呼び、その間にスタックを使うので、上の方法では正しく読めません。次の2つを使います。

```text
p g_fault_what
bt
```

`g_fault_what`が`"unexpected interrupt"`なら、登録していない例外か割り込みです。`bt`では、`default_handler`の次の行が、起きた場所です。

### 7.3 読み方

| 起きたこと | 保存されたPCが指す場所 |
| --- | --- |
| 未定義命令、特権命令、アクセス、浮動小数点の例外 | 原因の命令 |
| 割り込み、`INT`命令、`BRK`命令 | 次に実行するはずだった命令 (`SMOVF`など一部の長い命令の途中なら、その命令) |

例外か割り込みかを見分ける方法は、[起動処理の解説の9.6](../template/doc/起動処理の解説.md#96-default_handlerで止まったときの調べ方)にあります。

## 8. 参考にした資料

[RX65N Group, RX651 Group User's Manual: Hardware](https://www.renesas.com/en/document/mah/rx65n-group-rx651-group-users-manual-hardware) Rev.2.40 (R01UH0590EJ0240)

| 章 | ページ | 確かめたこと |
| --- | --- | --- |
| 2.6.1、2.6.2 | 172〜173 | 2つの表の場所、大きさ、例外の並び |
| 14.3.1、14.3.2 | 415〜416 | 保存されるPCの値、使う表 |
| 14.5 | 418 | CPUが保存、変更する内容と、表を読む番地 |
| 15.2.2、15.2.3 | 425〜426 | `IER` (許可) と`IPR` (優先レベル) |
| 15.2.26 | 451 | `SLIBR185`での割り当て |
| 表15.3 | 453 | USB0の要因番号が62であること |
| 15.3.1、表15.5 | 460〜465 | 割り込みの番号。27、28、29、185番 |

[RX Family RXv2 Instruction Set Architecture User's Manual: Software](https://www.renesas.com/en/document/mas/rx-family-rxv2-instruction-set-architecture-users-manual-software) Rev.1.00 (R01US0071EJ0100) の32〜33ページにも、2つの表の説明があります。

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 2章の登録内容 | 14プロジェクトの`.elf`から、2つの表の全要素を読み出した |
| 4章の1と2 | `demo`の複製で、29番に登録されることを確かめた。タイマは動かしていない |
| 5章 | `demo`の複製をビルドし、表と命令を調べた。「(推定)」の動作は試していない |
| 7.1、7.2 | `demo`と`usb_no_rtos/template`の複製に`INT`命令を入れ、GDB内蔵シミュレータで起きた場所を表示できた。FreeRTOSを使うプロジェクトと基板では試していない |
