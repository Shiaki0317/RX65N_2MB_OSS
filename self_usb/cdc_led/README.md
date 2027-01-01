# PCからの文字でLEDを操作する (自作ライブラリ、RTOSあり)

PCから送った`1`と`0`で、LED2を点灯、消灯します。[cdc_echo](../cdc_echo/README.md)の「文字を返す」処理を、「文字を命令として実行する」処理に変えたものです。接続とジャンパは[self_usb](../README.md#接続)のとおりです。

## 命令

| PCから送る文字 | 動作 | PCへの返事 |
| --- | --- | --- |
| `1` | LED2 (赤) が点灯 | `LED2 on` |
| `0` | LED2が消灯 | `LED2 off` |
| 改行 | 何もしない | なし |
| その他 | 何もしない | `? (0 or 1)` |

LED0は動作中に点滅し、LED1はPCに認識されている間、点灯します。ケーブルを抜いても、LED2は最後の状態のままです。PCの`lsusb`では`cafe:4013`と見えます。

## 試し方

`make run`を動かしたまま、別のターミナルで実行します。

```bash
PORT=$(ls /dev/serial/by-id/usb-RX65N_Study_RX65N_Self_LED*)
stty -F "$PORT" raw -echo
cat "$PORT" &
echo 1 > "$PORT"      # 点灯
echo 0 > "$PORT"      # 消灯
sleep 1; kill %1
```

## コマンド

`make`、`make test-sim`、`make run`の使い方は[cdc_echo](../cdc_echo/README.md#コマンド)と同じです。`make test-hw`は、命令ごとのLED2の状態と返事、約2万個の連続した命令、ケーブルの抜き差しに当たる状態からの復帰を調べます。ライブラリは`cdc_echo`と同じなので、`make test-host`はありません。

## cdc_echoから変えた所

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | エコーと、PCを起こす処理をなくし、`run_command` (1文字の命令を実行) を追加 |
| `include/app_config.h` | 製品名、製品番号、`CONTROL_LED` |
| `Makefile` | `TARGET` |
| `scripts/`、`tests/` | 検証の内容 |

命令を増やすには、`run_command`に`case`を加えます。
