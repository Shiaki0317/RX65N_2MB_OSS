# RX65N開発テンプレート (FreeRTOS)

RSK+ RX65N-2MBで新しいプログラムを作るときの出発点です。LEDの点滅、スイッチ、シリアル送信がFreeRTOSのタスクとして動きます。

**どこを変えると動作がどう変わるかは、[doc/変更ガイド.md](doc/変更ガイド.md)にまとめています。**

電源投入から動き出すまでの流れ、`startup.S`、レジスタ設定、リンカスクリプト、`vectors.c`の説明は、[doc/起動処理の解説.md](doc/起動処理の解説.md)にあります。クロックと周辺回路を、なぜその値に設定したかは、[doc/ハードウェア設定の解説.md](doc/ハードウェア設定の解説.md)で説明しています。

PCの環境構築と基板の接続は[demoの環境構築手順](../demo/doc/01_環境構築手順.md)、FreeRTOSの仕組みは[rtosの解説書](../rtos/doc/01_解説書.md)を参照してください。

## 最初の動作

- LED0が500msごとに点灯と消灯を繰り返す
- SW1 / SW2 / SW3を押すたびに、LED1 / LED2 / LED3が反転し、PCへ`SW1`などと送る
- 起動時に`RX65N template start`と送る (115200bps、8N1)

## 新しいプログラムを作る

テンプレートは変更せず、コピーして使います。`OSS`フォルダで実行します。`myapp`は好きな名前に変えられます。

```bash
cp -a template myapp
cd myapp
make clean
make sim
```

VS Codeで使う場合は、`.vscode/tasks.json`の「TEMPLATE:」の項目と、`.vscode/launch.json`の「RX65N TEMPLATE: E2 Lite」をコピーし、名前と`template`のパスを`myapp`に変えます。

## コマンド

| 操作 | コマンド | 基板 |
| --- | --- | --- |
| ビルド | `make` | 不要 |
| 動きを時系列で見る | `make sim` | 不要 |
| 動きが期待値と同じか調べる | `make test-sim` | 不要 |
| 今の動きを新しい期待値にする | `make sim-accept` | 不要 |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) | 必要 |
| 書き込みのみ | `make flash` | 必要 |
| クロック、ティック、異常停止の検証 | `make test-hw` | 必要 |
| GDBサーバーの展開 | `make debugger` | 不要 |

プログラムを変えると`make test-sim`は不合格になります。`make sim`で意図どおりの動きか確かめてから、`make sim-accept`で期待値を更新してください。

`make run`、`make flash`、`make test-hw`は、基板に入っているプログラムを書き換えます。

## どこに何を書くか

| ファイル | 内容 | 変更 |
| --- | --- | --- |
| `include/app_config.h` | 点滅の間隔、通信速度などの設定値 | **する** |
| `src/app.c` | 自分の処理 (タスク、スイッチの働き) | **する** |
| `tests/scenario.gdb` | `make sim`でスイッチを押す時刻 | 必要に応じて |
| `src/board.c`、`include/board.h` | LED、スイッチ、シリアル、クロック | 周辺機能を足すとき |
| `src/vectors.c` | 割り込みの登録 | 割り込みを足すとき |
| `include/FreeRTOSConfig.h` | FreeRTOSの設定 | 機能を足すとき |
| `src/main.c`、`include/app.h`、`src/startup.S`、`linker/`、`scripts/`、`third_party/` | 起動処理、道具、カーネル | しない |

`src`に加えた`.c`ファイルは、自動でビルドされます。

## タスクの構成

| タスク | 優先度 | すること |
| --- | --- | --- |
| `switch_task` | 3 | 5msごとにスイッチを読み、押した／離したときに`on_switch`を呼ぶ |
| `blink_task` | 2 | LEDを点滅させる |
| `log_task` | 1 | `app_log`で預かった文字列をシリアルへ送る |

シリアル送信は遅いため、`log_task`だけが行います。他のタスクは`app_log`で文字列を預け、すぐ自分の処理に戻ります。
