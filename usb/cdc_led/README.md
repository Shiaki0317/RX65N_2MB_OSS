# PCからの文字でLEDを操作する (TinyUSB + template)

[cdc_echo](../cdc_echo/README.md)をコピーし、「文字を返す」処理を「文字でLED2を操作する」処理に変えたものです。接続、ジャンパ、TinyUSBの版、USBの設定は`cdc_echo`と同じです。

## 命令

| PCから送る文字 | 動作 | PCへの返事 |
| --- | --- | --- |
| `1` | LED2 (赤) が点灯 | `LED2 on` |
| `0` | LED2が消灯 | `LED2 off` |
| 改行 | 何もしない | なし |
| その他 | 何もしない | `? (0 or 1)` |

LED0の点滅 (動作中) と、LED1の点灯 (PCに認識されている) は`cdc_echo`と同じです。USBケーブルを抜いても、LED2は最後の状態のままです。

## 試し方

`make run`を動かしたまま、別のターミナルで実行します。

```bash
PORT=/dev/serial/by-id/usb-RX65N_Study_RX65N_CDC_Echo_0001-if00
stty -F "$PORT" raw -echo
echo 1 > "$PORT"      # 点灯
echo 0 > "$PORT"      # 消灯
```

USBの設定を変えていないため、PCに見える名前は`RX65N_CDC_Echo`のままです。

返事も見るには、先に別のターミナルで`cat "$PORT"`を動かしておきます (`PORT=`の行も必要です)。

## コマンド

`make` / `make test-sim` / `make test-hw` / `make run`の使い方は`cdc_echo`と同じです。`make test-hw`は、命令ごとのLED2の状態と返事、約2万個の連続した命令、抜き差しに当たる状態からの復帰を調べます。

## cdc_echoから変えた所

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | `echo`をなくし、`run_command` (1文字の命令を実行) と`handle_commands` (届いた文字を順に処理) を追加 |
| `include/app_config.h` | `CONTROL_LED` (操作するLED) を追加、起動メッセージを変更 |
| `Makefile` | `TARGET` |
| `scripts/hw.py`、`scripts/usbhost.py`、`tests/sim.expected` | 検証の内容 |

命令を増やすには、`run_command`に`case`を加えます。返事は`REPLY_MAX` (16文字) 以内にしてください。
