# RX65N開発テンプレート (RTOSなし)

RSK+ RX65N-2MBで、RTOSを使わずに新しいプログラムを作るときの出発点です。LEDの点滅、スイッチ、シリアル送信を、1つのメインループで順に動かします。動作は、FreeRTOSを使う[template](../../template/README.md)と同じです。

考え方は[解説書](../doc/01_解説書.md)、作りながら学ぶ手順は[チュートリアルのステップ2](../../usb_no_rtos_tutorial/02_ひな形とメインループ/01_手順書.md)にあります。

## 最初の動作

- LED0が500msごとに点灯と消灯を繰り返す
- SW1 / SW2 / SW3を押すたびに、LED1 / LED2 / LED3が反転し、PCへ`SW1`などと送る
- 起動時に`RX65N template start`と送る (115200bps、8N1)

2026-12-30に、実機で`make test-hw`に合格しました。スイッチとシリアルの表示は、この検証に含まれません ([実施内容](../doc/03_実施内容.md))。

## 新しいプログラムを作る

テンプレートは変更せず、コピーして使います。`OSS`フォルダで実行します。`myapp`は好きな名前に変えられます。

```bash
cp -a usb_no_rtos/template usb_no_rtos/myapp
cd usb_no_rtos/myapp
make clean
make sim
```

## コマンド

| 操作 | コマンド | 基板 |
| --- | --- | --- |
| ビルド | `make` | 不要 |
| 動きを時系列で見る | `make sim` | 不要 |
| 動きが期待値と同じか調べる | `make test-sim` | 不要 |
| 今の動きを新しい期待値にする | `make sim-accept` | 不要 |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) | 必要 |
| 書き込みのみ | `make flash` | 必要 |
| クロック、時計、スタックの検証 | `make test-hw` | 必要 |
| GDBサーバーの展開 | `make debugger` | 不要 |

`make run`、`make flash`、`make test-hw`は、基板に入っているプログラムを書き換えます。

## どこに何を書くか

| ファイル | 内容 | 変更 |
| --- | --- | --- |
| `include/app_config.h` | 点滅の間隔、通信速度などの設定値 | **する** |
| `src/app.c` | 自分の処理 (`_poll`関数) と、呼ぶ順番 (`app_loop`) | **する** |
| `tests/scenario.gdb` | `make sim`でスイッチを押す時刻 | 必要に応じて |
| `src/board.c`、`include/board.h` | LED、スイッチ、シリアル、クロック、1msの時計 | 周辺機能を足すとき |
| `src/vectors.c` | 割り込みの登録 | 割り込みを足すとき |
| `src/log.c`、`include/log.h` | シリアルへの記録 | しない |
| `src/main.c`、`include/app.h`、`src/startup.S`、`linker/`、`scripts/` | 起動処理、道具 | しない |

`src`に加えた`.c`ファイルは、自動でビルドされます。

## 処理を加える

```c
static void my_poll(void)
{
    static uint32_t last;

    if (board_every(&last, 1000)) {
        /* 1000msごとにすること */
    }
}
```

`app_loop`から`my_poll();`を呼びます。**関数の中で待たないでください。** 1か所で待つと、すべての仕事が止まります。
