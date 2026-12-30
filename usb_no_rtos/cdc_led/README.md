# PCからの文字でLEDを操作する (TinyUSB、RTOSなし)

PCから`1`を送るとLED2が点き、`0`を送ると消えます。[usb/cdc_led](../../usb/cdc_led/README.md)を、RTOSを使わずに作り直したものです。命令と返事、試し方は[usb/cdc_led](../../usb/cdc_led/README.md)と同じです。

> 2026-12-30に、実機で`make test-hw`に合格しました ([実施内容](../doc/03_実施内容.md))。

コマンドと処理の流れは[cdc_echo](../cdc_echo/README.md)と同じです。`make test-hw`は、命令ごとのLED2の状態と返事、約2万個の連続した命令、抜き差しに当たる状態からの復帰を調べます。

## cdc_echoから変えた所

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | `echo`をなくし、`run_command` (1文字の命令を実行) と`handle_commands` (届いた文字を順に処理) を追加 |
| `include/app_config.h` | `CONTROL_LED` (操作するLED) を追加、起動メッセージを変更 |
| `Makefile` | `TARGET` |
| `scripts/hw.py`、`scripts/usbhost.py`、`tests/sim.expected` | 検証の内容 |

`run_command`と`handle_commands`は、RTOSありの`usb/cdc_led`と同じです。待つ処理がないため、変える必要がありませんでした。

命令を増やすときは、`run_command`の中で待たないでください。「1秒後に消す」ような命令では、時刻を覚えてすぐ戻り、別の`_poll`関数で消します。
