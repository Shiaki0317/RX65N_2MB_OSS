# board.c

[目次](README.md)

`src/board.c`は、**基板の部品を使えるようにし、簡単な関数で操作できるようにする**ファイルです。クロック、LED、スイッチ、1msのタイマ、シリアルを受け持ちます。

使い方は`include/board.h`にまとまっています。`main.c`や`app.c`は、レジスタを直接触らず、`board_`で始まる関数を呼びます。USBの設定は、別の[usb_port.c](11_usb_port.md)にあります。

## 1. 受け持つ部品

| 部品 | 使う端子、回路 | 初期化する関数 |
| --- | --- | --- |
| クロック | 24MHzの水晶、PLL | `clock_init` |
| LED0、LED1、LED2、LED3 | P73、PG7、PG6、PG5。Lowで点灯 | `gpio_init` |
| SW1、SW2、SW3 | P03、P05、P07。押すとLow | なし (リセット後の入力のまま) |
| 1msのタイマ | CMT0、割り込みの28番 | `timer_init`か`vApplicationSetupTimerInterrupt` |
| シリアル | SCI8、PJ2 (送信)、PJ1 (受信)。基板のUSBシリアル変換につながる | `uart_init` |

LEDとスイッチは、Lowのときに「点灯」「押した」になります。`board_`の関数は、これを1=点灯、1=押したに直して扱います。

## 2. プロジェクトごとの違い

`board.c`は4種類あります。

| 版 | 使うプロジェクト |
| --- | --- |
| A | `demo` |
| B | `rtos` |
| C | `template`、`usb`の5つ |
| D | `usb_no_rtos`の6つ |

`clock_init`、`gpio_init`、`board_sw_read`の処理は、4種類とも同じです。違いは次のとおりです。

| 項目 | A | B | C | D |
| --- | --- | --- | --- | --- |
| 1msのタイマを始める場所 | `board_init` | FreeRTOSの開始時 | FreeRTOSの開始時 | `board_init` |
| タイマの割り込みレベル | 5 | 1 | 1 | 5 |
| 割り込みを許可する場所 | `board_init`の最後 | 最初のタスクの開始時 | 最初のタスクの開始時 | `main`の`board_irq_enable` |
| 時刻を読む関数 | `board_millis` | FreeRTOSの関数 | FreeRTOSの関数 | `board_millis`、`board_every` |
| LEDの操作 | 4つまとめて | 4つまとめて | 1つずつ、反転も可 | 1つずつ、反転も可 |
| シリアルの送信 | 文字列。終わるまで待つ | 文字列。終わるまで待つ | 文字列。終わるまで待つ | 1文字。待たない |
| 通信速度を決める場所 | `board.c` | `board.c` | `app_config.h` | `app_config.h` |

FreeRTOSを使うBとCでは、CMT0をFreeRTOSの時計として使います。そのため、設定する関数の名前はFreeRTOSが決めた`vApplicationSetupTimerInterrupt`で、呼ぶのもFreeRTOSです。

## 3. 初期化

`main`が最初に`board_init`を呼びます。例はAの`demo`です。

```c
clock_init();
gpio_init();
timer_init();                   /* BとCにはない */
uart_init();
SYSTEM.PRCR.WORD = 0xA500;      /* 大事な設定を保護する */
__builtin_rx_setpsw('I');       /* 割り込みを許可する。Aだけ */
```

クロックを最初に設定するのは、タイマとシリアルの速さが、クロックを元に決まるためです。

### 3.1 clock_init

リセット直後のCPUは、240kHzの遅いクロックで動いています。これを120MHzへ切り替えます。

```text
水晶 24MHz → PLL ×10 = 240MHz ┬ ÷2 → ICLK   120MHz  CPU
                              └ ÷4 → PCLKB   60MHz  タイマ、シリアル、USBの操作
```

1. `PRCR`に`0xA503`を書き、クロックの設定の保護を外す
2. 水晶を動かし、安定するまで待つ
3. PLLを動かし、安定するまで待つ
4. `ROMWT`を2にする。ROMはCPUより遅いので、速くする前に待ち時間を入れる
5. `SCKCR`で、何分の1にするかを決める
6. `SCKCR3`で、PLLへ切り替える

**4から6の順番は変えないでください。** 先に切り替えると、CPUやROMの上限を超えます。

### 3.2 gpio_init

LEDの端子を、先に1 (消灯) にしてから出力に切り替えます。逆の順では、切り替えた瞬間に点灯します。

### 3.3 timer_init、vApplicationSetupTimerInterrupt

CMT0が1msごとに割り込みを起こすようにします。

```text
60MHz ÷ 8 = 7.5MHz    7.5MHz × 1ms = 7500回    CMCOR = 7500 - 1 = 7499
```

BとCの関数は`board_init`の後に呼ばれるので、`PRCR`の保護を、必要な間だけ自分で外します。

割り込みの受け口は[vectors.c](07_vectors.md#2-プロジェクトごとの違い)で登録します。

### 3.4 uart_init

SCI8を、115200bps、8ビット、パリティなし、ストップ1ビット、送信だけに設定します。

```text
BRR = 60MHz ÷ (8 × 115200) - 1 ≒ 64    実際の速さ 115385bps (誤差 +0.16%)
```

受信の端子も設定してありますが、受信は許可していません。

レジスタごとの値は[起動処理の解説の6章](../template/doc/起動処理の解説.md#6-レジスタ設定の一覧)に、その値を選んだ理由は[ハードウェア設定の解説](../template/doc/ハードウェア設定の解説.md)にあります。

## 4. 使える関数

「版」は、その関数がある版です。

| 関数 | 版 | 働き |
| --- | --- | --- |
| `board_init()` | 全部 | 初期化。最初に1回だけ呼ぶ |
| `board_led_write(mask)` | 全部 | 4つのLEDを、すべて指定の状態にする |
| `board_led_on(mask)`、`board_led_off(mask)`、`board_led_toggle(mask)` | C、D | 指定したLEDだけを、点灯、消灯、反転する |
| `board_led_read()` | A、B | 端子の実際の電圧から、点灯状態を調べる |
| `board_led_state()` | C、D | プログラムが出力した値から、点灯状態を調べる |
| `board_sw_read()` | 全部 | 押されているスイッチを調べる |
| `board_uart_puts(s)` | A、B、C | 文字列を送る。最後の文字を渡すまで戻らない |
| `board_uart_ready()`、`board_uart_putc(c)` | D | 次の1文字を送れるかを調べる、1文字を送る |
| `board_millis()` | A、D | 起動してからの時間 (ms)。約49日で0に戻る |
| `board_every(&last, ms)` | D | 指定した間隔がたつたびに、1回だけ`true`を返す |
| `board_irq_enable()`、`board_irq_disable()` | D | 割り込みを許可、禁止する |

`mask`は、1ビットが1つの部品を表す値です。CとDでは`LED0 | LED3`のように組み合わせます。

使うときの注意は次のとおりです。

- **`board_sw_read`は、その瞬間の状態を返すだけです。** 押した直後は接点が細かくオンとオフを繰り返すので、`app.c`などで、同じ状態が続いたかを調べています。
- **`board_uart_puts`は時間がかかります。** 1文字に約87µs、20文字なら約1.7msです。割り込みの中では呼ばないでください。
- **`board_uart_puts`を複数のタスクから呼ぶと、文字が混ざることがあります。** Cでは`app_log`を使います。送信は`log_task`だけが行います。
- **`board_uart_putc`は、`board_uart_ready`が`true`のときだけ呼びます。** 送れないときに書くと、前の文字が失われることがあります。
- **`board_every`は、呼ばれるのが遅れても回数を減らしません。** 長く止まった後は、追いつくまで続けて`true`を返します。

### CのLED操作で切り替えを禁止する理由

`led_update`は、`taskENTER_CRITICAL`と`taskEXIT_CRITICAL`の間でLEDの端子を変えます。1ビットを変えるだけでも、CPUの命令は「読む、変える、書く」の3つに分かれるためです。途中で別のタスクに切り替わると、相手が行った変更を消してしまいます。

Dにはこの囲みがありません。タスクがなく、割り込みの中でもLEDを操作しないので、途中で他の処理が端子を変えることがないためです。**DでLEDを割り込みの中から操作するように変えるときは、`board_irq_disable`などで守る必要があります。**

## 5. 変更するとき

### 5.1 通信速度

CとDは`include/app_config.h`、AとBは`src/board.c`の`UART_BAUD`を変えます。PC側も同じ値にします。

| `UART_BAUD` | `BRR` | 実際の速さ | 誤差 |
| --- | --- | --- | --- |
| 9600、19200 | 780、390 | - | 設定できない (`BRR`は255まで) |
| 38400 | 194 | 38462 | +0.16% |
| 57600 | 129 | 57692 | +0.16% |
| 115200 | 64 | 115385 | +0.16% |
| 230400 | 32 | 227273 | -1.36% |
| 460800 | 15 | 468750 | +1.73% |

**30000より遅い値にすると、ビルドが`UART_BAUD is too low`で止まります。** `BRR`は8ビットなので、この検査 (`_Static_assert`) がないと、9600では780のはずが12になり、誤った速さで動いてしまいます。

### 5.2 部品やタイマを加える

次の順で設定します。

1. `MSTP(...) = 0`で、周辺回路にクロックを送る
2. 回路を止めた状態で、動作を設定する
3. 端子を使うなら、`MPC`で機能を選び、最後に`PMR`を1にする
4. 割り込みを使うなら、`IPR`、`IR`、`IEN`を設定し、`vectors.c`に登録する
5. 回路を動かす

**`MSTP`は`PRCR`で保護されています。** `board_init`の中で、最後の`0xA500`より前に行ってください。後で行うなら`0xA502`で外し、終わったら`0xA500`で戻します。外さずに書くと、無視されます。

例は、`demo`にCMT1を加え、100msごとに数を増やすものです。`src/board.c`の`uart_init`の前に書きます。

```c
volatile uint32_t g_count;

static void timer1_init(void)
{
    MSTP(CMT1) = 0;
    CMT.CMSTR0.BIT.STR1 = 0;
    CMT1.CMCR.WORD = 0x00C2;               /* PCLKB/128, 割り込み許可 */
    CMT1.CMCNT = 0;
    CMT1.CMCOR = (uint16_t)(BOARD_PCLKB_HZ / 128UL / 10UL - 1UL);
    IPR(CMT1, CMI1) = 3;
    IR(CMT1, CMI1) = 0;
    IEN(CMT1, CMI1) = 1;
    CMT.CMSTR0.BIT.STR1 = 1;
}

void __attribute__((interrupt)) cmt1_isr(void)
{
    g_count++;
}
```

`board_init`の`timer_init();`の次の行に`timer1_init();`を加え、[vectors.cの4章](07_vectors.md#4-割り込みを追加する)のとおり29番に登録します。

### 5.3 クロック

`clock_init`を変えるときは、`board.h`の`BOARD_ICLK_HZ`と`BOARD_PCLKB_HZ`も合わせます。タイマとシリアルの値は、ここから計算されます。確かめる項目は[ハードウェア設定の解説の8章](../template/doc/ハードウェア設定の解説.md#8-値を変えるとき)にあります。

### 5.4 他のプロジェクトへ写す

同じ版でも、ファイルはプロジェクトごとにあります。直したら、同じ版のプロジェクトにも写します。`OSS`フォルダで次を実行し、4種類のままかを確かめます。

```bash
md5sum */src/board.c usb*/*/src/board.c | awk '{print $1}' | sort | uniq -c
```

## 6. うまく動かないとき

| 症状 | 疑う所 |
| --- | --- |
| `clock_init`の`MOOVF`の`while`で止まる | 水晶が動いていない |
| `clock_init`の`PLOVF`の`while`で止まる | PLLの設定 |
| 時刻が進まない | 割り込みを許可したか、28番に登録したか |
| シリアルの文字が化ける | PC側の速度、`UART_BAUD`、`BOARD_PCLKB_HZ` |
| 加えた周辺回路のレジスタに書いても変わらない | `MSTP`を0にしたか、そのとき`PRCR`の保護を外していたか |
| `default_handler`で止まる | [vectors.cの7章](07_vectors.md#7-default_handlerで止まったとき) |

## 7. 参考にした資料

[RX65N Group, RX651 Group User's Manual: Hardware](https://www.renesas.com/en/document/mah/rx65n-group-rx651-group-users-manual-hardware) Rev.2.40 (R01UH0590EJ0240、英語版)

| 章 | ページ | 内容 |
| --- | --- | --- |
| 9.2.1、9.2.4〜9.2.6、9.2.14 | 302〜309、318 | `SCKCR`、`SCKCR3`、`PLLCR`、`PLLCR2`、`OSCOVFSR` |
| 11.2.2、11.2.4 | 362、366 | 周辺回路へのクロック (`MSTPCRA`、`MSTPCRC`) |
| 13.1.1 | 410 | `PRCR`による保護 |
| 22.3.1〜22.3.4 | 817〜820 | 端子の向き、出力、入力、機能の切り替え |
| 23.2.1、23.4.1 | 849、892 | 端子の機能を選ぶ手順 |
| 29.2.1〜29.2.4 | 1310〜1312 | CMTのレジスタ |
| 37.2.9〜37.2.15 | 1620〜1649 | SCIのレジスタ、`BRR`の計算 |

端子の番号は、基板の回路図 R20UT3887EG0200 Rev.2.00によります。

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 2章の違い | 14プロジェクトの`board.c`を比べ、関数ごとに処理が同じかを調べた |
| LEDの操作が3つの命令に分かれること | `template`の`.elf`の命令を見た |
| 5.1の値 | 計算。9600でビルドが止まることは、`demo`、`rtos`、`template`の複製で確かめた。検査がないときに12になることは、検査を加える前の`demo`で確かめた |
| 5.2の例 | `demo`の複製でビルドし、GDB内蔵シミュレータでレジスタの値と29番の登録を確かめた。基板では動かしていない |
| 6章 | 仕組みからの推定。実際に起こしてはいない |
