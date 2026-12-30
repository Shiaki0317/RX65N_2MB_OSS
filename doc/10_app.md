# app.c

[目次](README.md)

`src/app.c`は、**そのプロジェクトで行いたい処理を書く**ファイルです。LEDの点滅、スイッチ、USBで受け取ったデータの扱いなどが入ります。

起動や基板の設定は、[main.c](09_main.md)と[board.c](08_board.md)が済ませています。`template`から自分のプログラムを作るとき、主に変えるのはこのファイルです。

## 1. プロジェクトごとの違い

`app.c`があるのは12プロジェクトで、中身はすべて違います。`demo`と`rtos`にはなく、`main.c`と`demo.c`が同じ役割を受け持ちます。

| プロジェクト | 主な処理 | 詳しい説明 (FreeRTOS版) |
| --- | --- | --- |
| `template` | LEDの点滅、スイッチ | [変更ガイド](../template/doc/変更ガイド.md) |
| `cdc_echo` | PCから届いた文字を、そのまま返す | [実装解説](../usb/doc/05_実装解説/cdc_echo.md) |
| `cdc_led` | PCから届いた`1`と`0`で、LED2を操作する | [実装解説](../usb/doc/05_実装解説/cdc_led.md) |
| `hid_keyboard` | スイッチを、キーボードのキーとしてPCへ送る | [実装解説](../usb/doc/05_実装解説/hid_keyboard.md) |
| `msc_ramdisk` | RAMの一部を、USBメモリとしてPCに見せる | [実装解説](../usb/doc/05_実装解説/msc_ramdisk.md) |
| `host_demo` | USBキーボードの文字と、USBメモリのファイル一覧を表示する | [実装解説](../usb/doc/05_実装解説/host_demo.md) |

どれにも、FreeRTOSを使う版 (`template`、`usb`) と使わない版 (`usb_no_rtos`) があります。この資料では、すべてに共通する作りを説明します。

## 2. 共通の作り

| | FreeRTOSを使う版 | 使わない版 |
| --- | --- | --- |
| 処理の単位 | `_task`で終わる関数。無限ループを持つ | `_poll`で終わる関数。することがなければ、すぐ戻る |
| 時間を待つ | `xTaskDelayUntil`。待つ間は他のタスクが動く | 待たない。`board_every`で、時間がたったかを調べる |
| 前回の状態を覚える | 関数の普通の変数 | `static`の変数 |
| 動かし始める | `app_init`でタスクを登録する | `app_loop`から順に呼ぶ |
| 急ぐ処理を先に行う | 優先度で決める | 決められない。どの処理も短くする |
| 記録を送る | `log_task` | `log.c`の`log_poll` |

同じLEDの点滅を比べると、次のようになります。

```c
/* FreeRTOSを使う版 */
static void blink_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        board_led_toggle(BLINK_LEDS);
        xTaskDelayUntil(&last, pdMS_TO_TICKS(BLINK_INTERVAL_MS));
    }
}
```

```c
/* 使わない版 */
static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}
```

点滅の間隔やLEDの番号などの値は、`include/app_config.h`にあります。値だけを変えるときは、`app.c`を直す必要はありません。

## 3. app_initとapp_loop

| 関数 | 呼ばれ方 | 内容 |
| --- | --- | --- |
| `app_init` | `main`から1回 | FreeRTOSを使う版は、キューとタスクの登録。使わない版は、起動メッセージ、LED、USBの準備 |
| `app_loop` | 使わない版だけ。`main`から何度も | `_poll`関数を順に呼ぶ |

FreeRTOSを使う版のタスクと優先度は、次のとおりです。数が大きいほど優先します。

| プロジェクト | 4 | 3 | 2 | 1 |
| --- | --- | --- | --- | --- |
| `template` | - | `switch_task` | `blink_task` | `log_task` |
| `cdc_echo`、`cdc_led` | - | `usb_task` | `blink_task` | `log_task` |
| `hid_keyboard` | `usb_task` | `switch_task` | `blink_task` | `log_task` |
| `msc_ramdisk` | - | `usb_task` | `access_task`、`switch_task`、`blink_task` | `log_task` |
| `host_demo` | `usb_task` | `power_task` | `storage_task`、`blink_task` | `log_task` |

USBはPCを待たせないように優先し、記録の送信は遅れてもよいので最後にしています。

## 4. 共通の部品

### 4.1 スイッチ

`template`、`hid_keyboard`、`msc_ramdisk`、`host_demo`が使います。

スイッチの接点は、押した直後に細かくオンとオフを繰り返します。そこで、5msごとに読み、**20ms続けて同じ状態のときだけ**、押した、または離したと判断します。

| 変数 | 意味 |
| --- | --- |
| `now` | 今読んだ状態 |
| `previous` | 1回前に読んだ状態 |
| `same_ms` | 同じ状態が続いている時間 |
| `stable` | 確定した状態 |

`template`では、確定した状態が変わったときに`on_switch`が1回呼ばれます。スイッチを押したときの動作を変えるなら、`on_switch`の中だけを直します。

### 4.2 記録 (app_log)

`app_log("文字列\r\n")`で、シリアルへ送ります。送り終わるのを待たずに戻るので、USBの処理の中からも呼べます。割り込みの中からは呼べません。

待たない代わりに、**ためる場所が足りないと、その文字列は丸ごと捨てられます。**

| 版 | ためられる量 | 渡せる文字列 |
| --- | --- | --- |
| `template`と`usb` (`host_demo`を除く) | 8個 | **`"..."`で直接書いたものだけ** |
| `usb/host_demo` | 16個。1個が159文字を超えると、超えた分は切り捨てる | 何でもよい |
| `usb_no_rtos` (`host_demo`を除く) | 256文字 | 何でもよい |
| `usb_no_rtos/host_demo` | 2048文字 | 何でもよい |

1行目の版は、文字列の中身ではなく、置き場所だけを渡します。関数の中の配列を渡すと、送る前に中身が変わり、違う文字が出ることがあります。他の版は、中身を写してためます。

### 4.3 USB

USBのサンプルは、初期化、繰り返し、`_cb`関数の3つに分かれます。

| 部分 | FreeRTOSを使う版 | 使わない版 |
| --- | --- | --- |
| 初期化 (`usb_port_init`と`tusb_init`) | `usb_task`の最初 | `app_init`から呼ぶ`usb_start` |
| 繰り返し (`tud_task`。`host_demo`は`tuh_task`) | `usb_task`の無限ループ | `app_loop` |

名前が`_cb`で終わる関数は、USBで何かが起きたときに、**TinyUSBが呼びます**。自分では呼びません。

| 関数の例 | 呼ばれるとき |
| --- | --- |
| `tud_mount_cb` | PCに認識された |
| `tud_umount_cb` | 切断された |
| `tud_cdc_rx_cb` | PCから文字が届いた (`cdc_echo`、`cdc_led`) |
| `tud_msc_read10_cb` | PCがディスクを読む (`msc_ramdisk`) |
| `tuh_hid_report_received_cb` | キーボードからキーの状態が届いた (`host_demo`) |

守ることは3つです。

- **`_cb`関数の中で待たない。** 呼ばれている間は、USBの他の処理が進みません。長い処理は、別のタスクか`_poll`関数に任せます。`host_demo`のファイル一覧がその例です。
- **名前を変えない。** TinyUSBが決めた名前です。
- **名前の誤りは、ビルドで見つからないことがあります。** `tud_mount_cb`を`tud_mounted_cb`と書き間違えると、警告もなくビルドが成功し、呼ばれないままになります。`tud_hid_get_report_cb`のように必ず要る関数なら、`undefined reference`のエラーになります。

## 5. 処理を加える

1秒ごとに`tick`と記録する例です。どちらも「`/* ---- 登録 ---- */`」の上に書き、最後に登録します。

### 5.1 FreeRTOSを使う版

```c
TASK_MEMORY(tick_task, 256);

static void tick_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        app_log("tick\r\n");
        xTaskDelayUntil(&last, pdMS_TO_TICKS(1000));
    }
}
```

`app_init`に加えます。

```c
    TASK_START(tick_task, 2);
```

- `TASK_MEMORY`は、タスクのスタックを用意します。256は1KBです。
- 優先度は1〜4です。
- **無限ループの中に、必ず待つ処理を入れます。** ないと、そのタスクより優先度の低いタスクが動けません。
- タスクの関数から戻ってはいけません。終えるときは`vTaskDelete(NULL)`を呼びます。

### 5.2 使わない版

```c
static void tick_poll(void)
{
    static uint32_t last;

    if (board_every(&last, 1000)) {
        app_log("tick\r\n");
    }
}
```

`app_loop`に加えます。

```c
    tick_poll();
```

- `last`には`static`が必要です。ないと、呼ばれるたびに前回の時刻を忘れます。
- **待つループを書かないでください。** すべての処理が止まります。
- 長い処理は、何回かに分けて少しずつ進めます。

`make sim`で、記録が出る時刻を確かめられます。最初の`tick`は、使う版では起動の直後、使わない版では1秒後に出ます。

動作を変えると、`make test-sim`は期待値と違うので不合格になります。変えたとおりの動きなら、`make sim-accept`で新しい期待値にします。

## 6. うまく動かないとき

| 症状 | 疑う所 |
| --- | --- |
| 加えた処理が動かない | `app_init`に`TASK_START`を、または`app_loop`に`_poll`関数を書いたか |
| 全部が止まる (使わない版) | どこかの`_poll`関数か`_cb`関数で待っていないか |
| 一部だけ止まる (使う版) | 優先度の高いタスクに、待つ処理があるか |
| 記録の一部が出ない | 短い間に多く記録して、ためる場所が足りなくなっていないか |
| 記録の文字が違う | 4.2の「直接書いたものだけ」の版で、配列を渡していないか |
| `_cb`関数が呼ばれない | 名前の誤り |
| `rtos_fault`、`app_fault`で止まる | [main.cの3章](09_main.md#3-異常停止) |

## 7. 参考にした資料

- このリポジトリの12個の`app.c`、`app.h`、`app_config.h`、`log.c`
- 使い方の例: [変更ガイド](../template/doc/変更ガイド.md)、[タスクからの置き換え方](../usb_no_rtos/doc/01_解説書.md#3-タスクからの置き換え方)
- 順を追って作る方法: [USBチュートリアル](../usb_tutorial/README.md)、[RTOSなし版](../usb_no_rtos_tutorial/README.md)

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 1章から4章の内容 | 12個の`app.c`と`app_config.h`を読み、比べた |
| 4.2の捨てられる動作 | 2つの`template`の複製で多くの記録を続けて行い、シミュレータで、入りきらない文字列だけが出ないことを確かめた |
| 4.3の名前の誤り | `usb/cdc_echo`と`usb/hid_keyboard`の複製で、名前を変えてビルドした |
| 5章の例 | 2つの`template`の複製に加え、`make sim`で1秒ごとに`tick`が出ることを確かめた |
| 6章 | 仕組みからの推定。一部だけを上の方法で確かめた |

基板では試していません。
