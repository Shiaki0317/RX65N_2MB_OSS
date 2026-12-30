# FreeRTOS版LEDデモ (RSK+ RX65N-2MB)

`demo`と同じ動作を、FreeRTOS V11.3.3のタスクで実現したプログラムです。基板の接続と環境構築は[demo/doc](../demo/doc/README.md)と共通です。

仕組み、確認手順、タスクの追加方法は[doc/README.md](doc/README.md)にまとめています。

## 使い方

コマンドは`OSS/rtos`で実行します。VS Codeでは`OSS`フォルダを開き、名前が「RTOS:」で始まるタスクを使います。

| 操作 | コマンド |
| --- | --- |
| ビルド | `make` |
| シミュレータ検証 (基板不要) | `make test-sim` |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) |
| 書き込みのみ | `make flash` |
| 実機の自動検証 | `make test-hw` |
| GDBサーバーの展開 (初回のみ) | `make debugger` |
| 実機デバッグ | VS CodeのF5 → RX65N RTOS: E2 Lite |

`demo`と`rtos`は同じフラッシュを使うため、後から書き込んだほうだけが残ります。

## 動作

- LED0〜3が200ms間隔で順に点灯する
- SW1: パターン切り替え、SW2: 速度、SW3: 一時停止／再開
- 起動時に、USBシリアル (115200 8N1) へメッセージを送る

## demoとの違い

| 項目 | demo | rtos |
| --- | --- | --- |
| LEDとスイッチの処理 | `main`のループで1msごと | `demo`タスク (優先度2) で1msごと |
| 起動メッセージ | LEDの処理の前に送る | `message`タスク (優先度1) がLEDの処理と並行して送り、終わると自分を削除する |
| 1msの時刻 | CMT0割り込みでカウント | CMT0割り込みをRTOSのティックに使う |
| 割り込みの許可 | `board_init` | 最初のタスクの開始時 |

LEDとスイッチの規則を書いた`src/demo.c`と`include/demo.h`は、`demo`と同じファイルです。

## 構成

| 場所 | 内容 |
| --- | --- |
| `src/main.c` | タスクの作成と処理、異常時の停止 |
| `src/board.c` | クロック、端子、シリアル、ティック用タイマ |
| `src/vectors.c` | ベクタ27 (SWINT、タスク切り替え) と28 (CMT0、ティック) をカーネルへつなぐ |
| `include/FreeRTOSConfig.h` | FreeRTOSの設定 |
| `third_party/FreeRTOS-Kernel/` | カーネル本体とRXv2用ポート (`RX600v2`)。変更しない |

カーネルは[公式リポジトリ](https://github.com/FreeRTOS/FreeRTOS-Kernel)のV11.3.3 (コミット`89592801`) から、必要なファイルだけを取り出したものです。ライセンスはMITです。版の変え方は[環境構築手順の7章](../demo/doc/01_環境構築手順.md#7-freertosとtinyusbの版)にあります。

## 変更するときの注意

- メモリは静的に確保する設定です。タスクは`xTaskCreateStatic`で作ります。`xTaskCreate`は使えません。
- 割り込みの中からFreeRTOSのAPI (`〜FromISR`) を呼ぶ場合、その割り込みの優先レベルは4以下にします。
- アサートの失敗やスタックあふれを検出すると、`rtos_fault`で停止します。デバッガで`g_fault_what`と`g_fault_line`を見ると理由が分かります。
- `make test-sim`では、GDBが割り込みを代わりに起こします。タイマの周期や実際の割り込みは`make test-hw`で確認します。
- 動作を変えたら、`tests/sim.expected`と`scripts/hw.py`の期待値も直します。
