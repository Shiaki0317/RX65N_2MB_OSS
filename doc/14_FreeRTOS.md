# FreeRTOS

[目次](README.md)

FreeRTOSは、**処理を「タスク」という単位に分け、短い時間で切り替えながら動かす**ソフトウェアです。この資料では、FreeRTOSのファイルの構成、設定 (`FreeRTOSConfig.h`)、基板とのつなぎ方をまとめます。

使っているのは、`rtos`、`template`、`usb`の5つの、合わせて7プロジェクトです。`demo`と`usb_no_rtos`は使いません。

タスク、優先度、ティックが初めてなら、先に[rtosの解説書](../rtos/doc/01_解説書.md)を読んでください。

## 1. ファイルの構成

| ファイル | 内容 | 変更 |
| --- | --- | --- |
| `include/FreeRTOSConfig.h` | 設定 (2章) | してよい |
| `third_party/FreeRTOS-Kernel/` | FreeRTOS本体。版はV11.3.3 | しない |
| `src/board.c` | 時計に使うタイマの設定 (4章) | 通常はしない |
| `src/vectors.c` | FreeRTOSの割り込み2つの登録 (4章) | 27番と28番は変えない |
| `src/main.c` | 動かし始める処理と、異常停止 ([説明](09_main.md)) | 通常はしない |
| `include/app.h` | タスクを作る`TASK_MEMORY`と`TASK_START`。`rtos`にはない | 通常はしない |
| `src/app.c` | 自分のタスク ([説明](10_app.md))。`rtos`では`main.c`に書く | する |

**`FreeRTOSConfig.h`と`FreeRTOS-Kernel`は、7プロジェクトですべて同じ内容です。**

`FreeRTOS-Kernel`の中は、次のとおりです。

| ファイル | 内容 |
| --- | --- |
| `tasks.c` | タスクの切り替えと時間の管理 |
| `queue.c` | キュー、セマフォ、ミューテックス |
| `list.c` | 上の2つが使う、内部の一覧 |
| `timers.c`、`event_groups.c`、`stream_buffer.c` | 追加の機能。今のサンプルでは使っていない |
| `portable/GCC/RX600v2/port.c`、`portmacro.h` | RX用の部分。レジスタの保存と復元など |

`Makefile`は全部をコンパイルしますが、使わない関数は最後に捨てるので、プログラムは大きくなりません。

動的にメモリを確保するためのソース (`portable/MemMang/heap_4.c`など) は、使わないので入れていません。

版の調べ方と新しい版への変え方は、[環境構築手順の7章](../demo/doc/01_環境構築手順.md#7-freertosとtinyusbの版)にあります。

## 2. FreeRTOSConfig.hの設定

FreeRTOSは、このファイルを読み込んで動作を決めます。ファイル名はFreeRTOSが決めています。

「消すと」の列は、その行を消してビルドした結果です。**「標準の値」とあるものは、警告なしで標準の値に変わります。** 名前を打ち間違えたときも同じです。

### 2.1 時間と切り替え

| 名前 | 値 | 意味 | 消すと |
| --- | --- | --- | --- |
| `configTICK_RATE_HZ` | 1000 | 時計を進める割り込み (ティック) の、1秒の回数。1ティックは1ms | エラー |
| `configTICK_TYPE_WIDTH_IN_BITS` | 32ビット | 時刻の変数の大きさ。約49.7日で0に戻る | エラー |
| `configUSE_PREEMPTION` | 1 | 優先度の高いタスクが動けるようになったら、すぐ切り替える | エラー |
| `configMAX_PRIORITIES` | 5 | 優先度の段階の数。使えるのは0〜4 | エラー |
| `configMINIMAL_STACK_SIZE` | 128 | することがないときに動く、アイドルタスクのスタック。単位は4バイトで、512バイト | エラー |
| `configMAX_TASK_NAME_LEN` | 12 | タスク名の長さの上限。終わりの印を含むので11文字まで。超えた分は切り捨てる | 標準の値 (16) |
| `configCPU_CLOCK_HZ`、`configPERIPHERAL_CLOCK_HZ` | 120MHz、60MHz | クロックの速さ。今の作りでは使われず、変えても動作は変わらない | 影響なし |

**`configTICK_RATE_HZ`は1000のまま使ってください。** 100にすると、`pdMS_TO_TICKS(5)`のような10ms未満の時間が0になります。`template`は、`xTaskDelayUntil`に0を渡した所で異常停止しました。

### 2.2 割り込み

| 名前 | 値 | 意味 | 消すと |
| --- | --- | --- | --- |
| `configKERNEL_INTERRUPT_PRIORITY` | 1 | FreeRTOS自身の割り込みのレベル | エラー |
| `configMAX_SYSCALL_INTERRUPT_PRIORITY` | 4 | FreeRTOSの関数を呼んでよい割り込みの、レベルの上限 (5章) | エラー |

### 2.3 メモリ

| 名前 | 値 | 意味 | 消すと |
| --- | --- | --- | --- |
| `configSUPPORT_STATIC_ALLOCATION` | 1 | スタックなどを、自分で用意した変数に置く | エラー |
| `configSUPPORT_DYNAMIC_ALLOCATION` | 0 | 実行中にメモリを確保しない | エラー (標準は1で、必要なソースがない) |
| `configKERNEL_PROVIDED_STATIC_MEMORY` | 1 | アイドルタスクのメモリは、FreeRTOSが用意する | エラー |

使うメモリの量はビルドの時点で決まり、`make`の最後の表に出ます。実行中に足りなくなることはありません。

**作る関数は、名前が`Static`で終わるものだけが使えます。** `xTaskCreate`と書くと、`implicit declaration of function`のエラーになります。

### 2.4 使う機能

1で使い、0で使いません。「消すと」の標準の値は、どれも0です。

| 名前 | 値 | 意味 | 消すと |
| --- | --- | --- | --- |
| `configUSE_MUTEXES` | 1 | ミューテックス。TinyUSBが使う | `usb`ではエラー。他は標準の値 |
| `configUSE_TIMERS` | 0 | ソフトウェアタイマ (6.2) | 標準の値 |
| `configUSE_IDLE_HOOK`、`configUSE_TICK_HOOK` | 0 | アイドル中やティックごとに、自分の関数を呼ぶ | エラー |
| `configUSE_TRACE_FACILITY` | 0 | タスクの一覧を調べる機能 | 標準の値 |
| `INCLUDE_xTaskDelayUntil` | 1 | 一定の間隔で待つ関数 | エラー |
| `INCLUDE_vTaskDelay` | 1 | 指定した時間だけ待つ関数 | `usb/host_demo`ではエラー。使っていなければ影響なし |
| `INCLUDE_vTaskDelete` | 1 | タスクを終える関数 | 使っていればエラー |
| `INCLUDE_uxTaskGetStackHighWaterMark` | 1 | スタックの残りを調べる関数 (7章) | 使っていればエラー |

`configUSE_IDLE_HOOK`を1にしたら、`vApplicationIdleHook`を自分で書きます。書かないと`undefined reference`のエラーになります。`configUSE_TICK_HOOK`と`vApplicationTickHook`も同じです。

### 2.5 異常の検出

| 名前 | 値 | 意味 | 消すと |
| --- | --- | --- | --- |
| `configASSERT(x)` | `rtos_fault`を呼ぶ | 使い方の誤りを見つけたら止まる | 検査がなくなる |
| `configCHECK_FOR_STACK_OVERFLOW` | 2 | スタックあふれを調べる。0は調べない。2は1より詳しい | 検査がなくなる |

**この2つは残してください。** 消してもビルドは成功しますが、間違えたときに理由が分からないまま動作がおかしくなります。`template`で減るプログラムは、`configASSERT`が788バイト、スタックの検査が96バイトだけです。

## 3. タスクが切り替わる仕組み

規則は1つです。**動けるタスクのうち、優先度が最も高いものを動かします。** 同じ優先度のタスクが複数動けるときは、1msごとに交代します。

切り替わるきっかけは、次のとおりです。

| きっかけ | 例 |
| --- | --- |
| 今のタスクが待ちに入った | `xTaskDelayUntil`、`xQueueReceive` |
| 時間がたって、優先度の高いタスクが動けるようになった | 1msごとのティック |
| 他のタスクや割り込みが、待っているタスクを起こした | `xQueueSend`、`xTaskNotifyGive` |

切り替えるとき、今のタスクのレジスタを、そのタスクのスタックに保存します。だから、タスクごとにスタックが必要です。

## 4. 基板とのつなぎ方

FreeRTOSは、割り込みを2つ使います。どちらも優先レベルは1です。

| ベクタ | 起こすもの | 処理 (`port.c`) | 役割 |
| --- | --- | --- | --- |
| 27 | プログラムがSWINTRレジスタに1を書く | `vSoftwareInterruptISR` | タスクを切り替える |
| 28 | タイマCMT0 | `vTickISR` | 1msごとに時刻を進める |

動き始めるまでの順番は、次のとおりです。

```text
main → vTaskStartScheduler        アイドルタスクを作る
        → xPortStartScheduler (port.c)
            → vApplicationSetupTimerInterrupt (board.c)   CMT0を1msで動かす
            → SWINTの割り込みを許可
            → 優先度が最も高いタスクを始める               ここでCPUが割り込みを受け付け始める
```

自分で用意する部分は、次の3つです。すべて用意してあります。

| 用意するもの | 場所 |
| --- | --- |
| ベクタ27と28への登録 | `vectors.c` |
| `vApplicationSetupTimerInterrupt` | `board.c` |
| `vApplicationStackOverflowHook`、`rtos_fault` | `main.c` |

**CMT0はFreeRTOSが使うので、他の用途には使えません。** 別のタイマが必要なら、CMT1などを使います。

## 5. 割り込みからFreeRTOSを使う

割り込みの優先レベルで、できることが決まります。

| 割り込みのレベル | FreeRTOSの関数 | タスクの`taskENTER_CRITICAL`で |
| --- | --- | --- |
| 1〜4 | 名前が`FromISR`で終わるものだけ呼べる | 待たされる |
| 5〜15 | 一切呼べない | 待たされない |

レベル5以上から呼ぶと、`configASSERT`が見つけて異常停止します。

割り込みでタスクを起こす例です。割り込みの中では短く済ませ、時間のかかる処理はタスクに任せます。

```c
static TaskHandle_t s_wait_task;

void __attribute__((interrupt)) my_interrupt(void)
{
    BaseType_t woken = pdFALSE;

    vTaskNotifyGiveFromISR(s_wait_task, &woken);
    portYIELD_FROM_ISR(woken);              /* 起こしたタスクの優先度が高ければ、すぐ切り替える */
}

TASK_MEMORY(wait_task, 256);

static void wait_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);    /* 起こされるまで待つ */
        app_log("interrupt\r\n");
    }
}
```

`app_init`に加えます。

```c
    s_wait_task = TASK_START(wait_task, 3);
```

割り込みの登録と優先レベルの設定は、[vectors.cの資料](07_vectors.md)のとおりに行います。割り込みは、`s_wait_task`に値が入ってから許可します。

## 6. タスクどうしのやり取り

### 6.1 使い分け

| 目的 | 使うもの | 使っている例 |
| --- | --- | --- |
| データを順番に渡す | キュー (`xQueueSend`、`xQueueReceive`) | `app_log`と`log_task` |
| 決まったタスクを起こす | タスク通知 (`xTaskNotifyGive`、`ulTaskNotifyTake`) | `msc_ramdisk`のアクセス表示 |
| 出来事の種類も伝える | タスク通知 (`xTaskNotify`、`xTaskNotifyWait`) | `host_demo`のファイル一覧 |
| 同じ装置を同時に使わせない | ミューテックス (`xSemaphoreTake`、`xSemaphoreGive`) | TinyUSBの中 |
| 数行だけ邪魔されたくない | `taskENTER_CRITICAL`、`taskEXIT_CRITICAL` | `board.c`のLEDの操作 |

- `taskENTER_CRITICAL`の間は、レベル4以下の割り込みも止まります。**中で待つ関数を呼ばず、短く終えます。**
- 複数のタスクが同じ変数を読み書きするときは、上のどれかを使います。

ミューテックスの例です。`xSemaphoreCreateMutexStatic`を、`app_init`でタスクより先に呼びます。

```c
#include "semphr.h"

static SemaphoreHandle_t s_uart_mutex;

static void say(const char *text)
{
    xSemaphoreTake(s_uart_mutex, portMAX_DELAY);
    board_uart_puts(text);
    xSemaphoreGive(s_uart_mutex);
}
```

```c
    static StaticSemaphore_t memory;

    s_uart_mutex = xSemaphoreCreateMutexStatic(&memory);
```

シリアルに送るすべてのタスクが、`say`を使う必要があります。1つでも`board_uart_puts`を直接呼ぶと、文字が混ざることがあります。`template`と`usb`では`log_task`だけが送るので、普段は`app_log`を使えば十分です。

### 6.2 ソフトウェアタイマを使う

タスクを作らずに、決まった時間ごとに関数を呼べます。`FreeRTOSConfig.h`の`configUSE_TIMERS`の行を、次の4行に変えます。1にするだけでは、残りの3つがないというエラーになります。

```c
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               2
#define configTIMER_QUEUE_LENGTH                8
#define configTIMER_TASK_STACK_DEPTH            256
```

`app.c`に書きます。

```c
#include "timers.h"

static void on_timer(TimerHandle_t timer)
{
    (void)timer;
    app_log("timer\r\n");
}
```

`app_init`に加えます。`pdTRUE`は繰り返し、`pdFALSE`は1回だけです。

```c
    static StaticTimer_t memory;
    TimerHandle_t timer = xTimerCreateStatic("timer", pdMS_TO_TICKS(1000), pdTRUE, NULL, on_timer, &memory);

    (void)xTimerStart(timer, 0);
```

`on_timer`は、FreeRTOSが作る1つのタスクから呼ばれます。**中で待つと、他のタイマも遅れます。** 上の例では、プログラムが約1.6KB、RAMが約1.4KB増えます。

## 7. スタックとメモリ

タスク1つに必要なRAMは、スタックと管理領域 (84バイト) の合計です。`TASK_MEMORY(名前, 256)`なら、1024 + 84 = 1108バイトです。

優先度の段階を1つ増やすと、20バイト増えます。

### スタックの残りを調べる

タスクの中で次のように書き、デバッガで`p g_stack_free`を実行します。

```c
volatile UBaseType_t g_stack_free;

    g_stack_free = uxTaskGetStackHighWaterMark(NULL);   /* 無限ループの中に書く */
```

値は、これまでで最も少なかったときの残りです。**単位は4バイト**なので、75なら300バイトです。一度も通っていない処理の分は含まれないので、余裕を持たせてください。

### スタックあふれの検出には限界がある

FreeRTOSは、タスクを切り替えるときに、スタックの端の16バイトが書き換わっていないかを調べます。あふれた瞬間には分かりません。

512バイトのスタックに配列を置いて、試した結果です。

| 配列の大きさ | 結果 |
| --- | --- |
| 450バイト | 動いた |
| 500バイト | `rtos_fault`で止まり、タスク名が分かった |
| 600バイト | **見つける前に隣の変数を壊し、理由が分からないまま動かなくなった** |

500バイトの場合も、`configCHECK_FOR_STACK_OVERFLOW`を1にすると見つけられませんでした。2のまま使います。

大きな配列は、タスクの関数の中に普通の変数として置かず、`static`を付けるか、`TASK_MEMORY`の数を増やします。

## 8. うまく動かないとき

異常停止したら、[main.cの3.1](09_main.md#31-理由の調べ方)の方法で`g_fault_what`と`g_fault_line`を見ます。

| 表示 | 原因の例 |
| --- | --- |
| `tasks.c:1903` | 優先度が`configMAX_PRIORITIES`以上。段階を3に減らしたときも、優先度3のタスクで起きる |
| `tasks.c:2423` | `xTaskDelayUntil`に渡した時間が0 |
| `queue.c:1195` | レベル5以上の割り込みから、FreeRTOSの関数を呼んだ |
| タスクの名前と0 | そのタスクのスタックがあふれた |

行番号はV11.3.3のものです。ファイルのその行を見ると、何を検査しているかが分かります。

| 症状 | 疑う所 |
| --- | --- |
| 優先度の低いタスクが動かない | 優先度の高いタスクに、待つ処理があるか |
| すべて止まり、理由も出ない | スタックが大きくあふれていないか。`default_handler`で止まっていないか |
| `undefined reference`で、名前が`vApplication`で始まる | 有効にした機能の関数を書いていない |
| `implicit declaration of function` | `Static`の付かない関数を使った。または`queue.h`、`semphr.h`、`timers.h`を読み込んでいない |

## 9. 参考にした資料

- FreeRTOSの[FreeRTOS.h](../template/third_party/FreeRTOS-Kernel/include/FreeRTOS.h) (設定の標準の値と検査)、[task.h](../template/third_party/FreeRTOS-Kernel/include/task.h)、[stack_macros.h](../template/third_party/FreeRTOS-Kernel/include/stack_macros.h) (スタックの検査)
- RX用の部分: [port.c](../template/third_party/FreeRTOS-Kernel/portable/GCC/RX600v2/port.c)、[portmacro.h](../template/third_party/FreeRTOS-Kernel/portable/GCC/RX600v2/portmacro.h)
- 関連する資料: [rtosの解説書](../rtos/doc/01_解説書.md) (基本の説明)、[タスク追加手順](../rtos/doc/04_タスク追加手順.md)、[変更ガイド](../template/doc/変更ガイド.md) (手を動かす例と失敗例)

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 1章の「同じ内容」 | 7プロジェクトのファイルを比べた |
| 2章の「消すと」 | `template`の複製で1行ずつ消してビルドした。`configUSE_MUTEXES`などは、`usb/cdc_echo`と`usb/host_demo`の複製でも試した |
| 5章の例 | `template`の複製で、シミュレータから割り込みを1回起こし、`interrupt`と出ることを確かめた |
| 6章の例 | `template`の複製に加え、`make sim`で1秒ごとに記録が出ることを確かめた |
| 7章の残りとあふれ | `template`の複製をシミュレータで動かした |
| 7章と6.2の大きさ | ビルド結果を比べた |
| 8章の表示 | `template`の複製で、1つずつ誤りを起こした |

この資料のために基板は動かしていません。シミュレータには割り込みの優先順位を決める回路がないため、5章の表はソースの内容によります。8章の下の表は、一部が仕組みからの推定です。
