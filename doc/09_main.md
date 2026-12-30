# main.c

[目次](README.md)

`src/main.c`は、**準備を決まった順に行い、LEDやUSBなどの処理を動かし始める**ファイルです。異常を見つけたときに止まる場所も、ここにあります (`demo`を除く)。

`main`は、リセットの後に[startup.S](03_startup.md)から呼ばれます。このとき、変数の準備は終わっていて、割り込みは禁止されています。

## 1. プロジェクトごとの違い

`main.c`は4種類あります。分かれ方は[board.c](08_board.md#2-プロジェクトごとの違い)と同じです。

| 版 | プロジェクト | 処理の動かし方 | 自分の処理を書く場所 | 異常停止の関数 |
| --- | --- | --- | --- | --- |
| A | `demo` | `main`の中の無限ループ | `main.c`、`demo.c` | なし |
| B | `rtos` | FreeRTOSのタスク | `main.c`、`demo.c` | `rtos_fault` |
| C | `template`、`usb`の5つ | FreeRTOSのタスク | `app.c` | `rtos_fault` |
| D | `usb_no_rtos`の6つ | 無限ループで`app_loop`を呼ぶ | `app.c` | `app_fault` |

**CとDの`main.c`は、普段は変更しません。** USBのサンプルも、ひな形と同じ`main.c`のままです。

## 2. mainの流れ

| 順番 | A | B | C | D |
| --- | --- | --- | --- | --- |
| 1 | `g_boot_magic`を確認 | 同じ | 同じ | 同じ |
| 2 | `board_init` | 同じ | 同じ | 同じ |
| 3 | `demo_init` | `demo_init`、タスクを2つ登録 | `app_init` | `app_init` |
| 4 | 起動メッセージを送る | - | - | - |
| 5 | - (`board_init`の中で許可済み) | `vTaskStartScheduler` | `vTaskStartScheduler` | `board_irq_enable` |
| 6 | 無限ループ | タスクが動く | タスクが動く | 無限ループ |

割り込みが許可されるのは、Aでは2の最後、BとCでは5の中、Dでは5です。

### 2.1 g_boot_magicの確認

```c
#define BOOT_MAGIC 0x52583635u

volatile uint32_t g_boot_magic = BOOT_MAGIC;

while (g_boot_magic != BOOT_MAGIC) { }
```

初期値のある変数が、ROMからRAMへ正しく写されたかを確かめます。違っていれば、ここで止まります。値に特別な意味はなく、偶然には一致しにくい数を選んでいます (文字にすると`RX65`)。

`volatile`は、毎回メモリから読ませる指定です。ないと、コンパイラが「必ず一致する」と考えて、確認を省くことがあります。

### 2.2 A: demoのループ

```c
last = board_millis();
for (;;) {
    if (board_millis() != last) {
        last++;
        g_led_mask = demo_tick_1ms(&g_demo, board_sw_read());
        board_led_write(g_led_mask);
    }
}
```

時刻が進むたびに、スイッチを読み、LEDを更新します。`last`は今の時刻にそろえず、1ずつ増やします。処理が遅れても、遅れた分を後で続けて行い、1msごとの回数が合うようにするためです。

LEDの模様とスイッチの処理は`demo.c`にあり、`main.c`は値を渡すだけです。

### 2.3 B: rtosのタスク

Aと同じ動作を、2つのタスクに分けています。

| タスク | 優先度 | 処理 |
| --- | --- | --- |
| `demo_task` | 2 | 1msごとに、スイッチを読み、LEDを更新する |
| `message_task` | 1 | 起動メッセージを1回送り、自分を削除する |

`demo_task`を優先するので、メッセージを送っている間もLEDの動きは遅れません。タスクの足し方は[タスク追加手順](../rtos/doc/04_タスク追加手順.md)にあります。

### 2.4 C: templateとusb

```c
int main(void)
{
    while (g_boot_magic != BOOT_MAGIC) { }

    board_init();
    app_init();
    vTaskStartScheduler();
    rtos_fault("scheduler", 0);
}
```

- `app_init`は`app.c`にあり、タスクとキューを登録します。登録しただけでは、まだ動きません。
- `vTaskStartScheduler`がタスクを動かし始めます。割り込みもここで許可されます。
- **`vTaskStartScheduler`からは戻りません。** 次の`rtos_fault`は、開始に失敗して戻ってきたときのためのものです。

### 2.5 D: usb_no_rtos

```c
    board_init();
    app_init();
    board_irq_enable();
    for (;;) {
        app_loop();
    }
```

- `app_init`は1回だけ呼ばれ、準備をします。割り込みはまだ禁止なので、`board_millis`の時刻は進みません。**`app_init`の中で、時間がたつのを待つ処理を書くと、終わらなくなります。**
- 割り込みは、準備がすべて終わってから許可します。準備の途中で割り込みの処理が動くのを防ぐためです。
- **`app_loop`は、待たずにすぐ戻るように書きます。** 中で待つと、USBもLEDもシリアルも、すべて止まります。

## 3. 異常停止

続けられない異常を見つけると、`rtos_fault` (B、C) か`app_fault` (D) で止まります。処理は同じです。

```c
void app_fault(const char *what, int line)
{
    board_irq_disable();
    g_fault_line = line;
    g_fault_what = what;
    for (;;) { }
}
```

割り込みを禁止し、理由を2つの変数に残して、その場で回り続けます。LEDの点滅も止まるので、見た目でも気付けます。

| 起きたこと | `g_fault_what` | `g_fault_line` | 版 |
| --- | --- | --- | --- |
| FreeRTOSの使い方の誤り (`configASSERT`) | ソースファイルの名前 | 行番号 | B、C |
| タスクのスタックがあふれた | タスクの名前 | 0 | B、C |
| スケジューラを開始できなかった | `"scheduler"` | 0 | B、C |
| 登録していない例外や割り込み | `"unexpected interrupt"` | 0 | D |
| TinyUSBの初期化に失敗した | `"tusb_init"` | 0 | USBのサンプル |
| 異常なし | 0 (NULL) | 0 | B、C、D |

- `vApplicationStackOverflowHook`は、スタックがあふれたときにFreeRTOSが呼ぶ関数です。名前はFreeRTOSが決めています。あふれ方によっては、見つけられないこともあります ([試した結果](14_FreeRTOS.md#スタックあふれの検出には限界がある))。
- BとCでは、登録していない例外や割り込みは`rtos_fault`ではなく、`vectors.c`の`default_handler`で止まります。
- Aには異常停止の仕組みがありません。例外と割り込みだけは`default_handler`で止まります。

### 3.1 理由の調べ方

基板では、デバッガで一時停止し、次を実行します。VS Codeのデバッグコンソールでは、先頭に`-exec`と空白を付けます。

```text
p g_fault_what
p g_fault_line
bt
```

`bt`は、どこから呼ばれて止まったかを順に表示します。

CとDでは、`make test-sim`が理由を表示して止まります。例は、`template`の`SWITCH_PRIORITY`を9にしたときです。優先度は4までなので、FreeRTOSが誤りを見つけます。

```text
FAULT third_party/FreeRTOS-Kernel/tasks.c:1903
NG: 途中で停止しました (build/sim.log)
```

示されるのは、誤りを見つけたFreeRTOSの行です。自分のどの行が原因かは、`bt`で`app.c`の行を探します。

### 3.2 自分の処理で使う

続けてはいけない状態を見つけたら、`app.c`から呼べます。

```c
if (size > sizeof(buffer)) {
    app_fault("buffer size", __LINE__);     /* Cではrtos_fault */
}
```

`__LINE__`は、その行の番号に置き換わります。文字列は、`"..."`で直接書いたものを渡してください。関数の中の配列を渡すと、後で中身が変わることがあります。

## 4. デバッガから見る変数

次の変数は、デバッガと`make test-hw`、`make test-sim`が名前で読みます。**名前を変えたり`static`にしたりしないでください。**

| 変数 | 版 | 内容 |
| --- | --- | --- |
| `g_boot_magic` | 全部 | 初期値が正しく写されたか |
| `g_fault_what`、`g_fault_line` | B、C、D | 異常停止の理由 |
| `g_demo`、`g_led_mask` | A、B | デモの状態、LEDの点灯状態 |

`volatile`を付けた変数は、プログラムが使っていないように見えても、値を書く処理が省かれません。

## 5. 変更するとき

| したいこと | 変える所 |
| --- | --- |
| LEDやUSBの処理を加える | C、Dは`app.c` ([書き方](10_app.md#5-処理を加える))。A、Bは`demo.c`か`main.c` |
| 周辺回路の初期化を加える | [board.cの5.2](08_board.md#52-部品やタイマを加える) |
| 起動メッセージを変える | A、Bは`main.c`。C、Dは`app_config.h`の`STARTUP_MESSAGE` |

順番には、次の決まりがあります。

- `board_init`を最初に呼びます。それより前では、シリアルもLEDも使えません。
- BとCでは、タスクの登録を`vTaskStartScheduler`より前に書きます。後に書いた処理は実行されません。
- Dの`board_irq_enable`は、`app_init`の後に置いたままにします。

## 6. うまく動かないとき

デバッガで一時停止し、止まっている場所を見ます。

| 止まっている場所 | 疑う所 |
| --- | --- |
| `main`の最初の`while` | リンカスクリプトか`startup.S`の変更 |
| `clock_init` | [board.cの6章](08_board.md#6-うまく動かないとき) |
| `rtos_fault`、`app_fault` | [3.1](#31-理由の調べ方)の方法で理由を見る |
| `default_handler` | [vectors.cの7章](07_vectors.md#7-default_handlerで止まったとき) |
| `app_loop`から呼んだ関数の中 (D) | 待つループを書いていないか |
| `prvIdleTask` (B、C) | 異常ではない。することがない間は、ここで回る |

Dで`app_loop`が戻らないと、`make test-sim`は`時間内に終わりません`と表示します。

## 7. 参考にした資料

- このリポジトリの`main.c`、`app.h`、`app.c`、`demo.c`、`FreeRTOSConfig.h`、`scripts/hw.py`、`tests/sim.gdb`
- [rtosの解説書の7章](../rtos/doc/01_解説書.md#7-異常の検出)、[起動処理の解説の4章](../template/doc/起動処理の解説.md#4-mainから定常状態まで) (`template`のレジスタの変化まで説明)
- FreeRTOSの[task.h](../rtos/third_party/FreeRTOS-Kernel/include/task.h)。`vTaskStartScheduler`と`vApplicationStackOverflowHook`の説明

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 1章の違い | 14プロジェクトの`main.c`を比べた |
| 2.1の停止 | `demo`の複製で、初期値を写す命令を外し、シミュレータで`while`に止まることを確かめた |
| 3.1の表示 | `template`の複製で優先度を9にした。`bt`で`app.c`の行が出ることも、シミュレータで確かめた |
| 3.2の呼び出し | `usb_no_rtos/template`の複製で`app_init`から`app_fault`を呼び、理由と行番号が出ることを確かめた |
| 6章の`時間内に終わりません` | `usb_no_rtos/template`の複製で、`app_loop`の中に100ms待つループを入れた |

スタックあふれは、[FreeRTOSの資料](14_FreeRTOS.md)を書くときにシミュレータで試しました。スケジューラの開始の失敗と`tusb_init`の失敗は、起こして試していません。どれも基板では試していません。
