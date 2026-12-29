# RSK+ RX65N-2MB 開発環境 (GCC for RX + Make + VS Code)

対象: Renesas Starter Kit+ for RX65N-2MB (R5F565NEDDFC, 水晶24MHz) / エミュレータ E2 Lite

詳しい手順書は[doc/README.md](doc/README.md)を参照。

## 準備 (初回のみ)

    make debugger                       # E2 Lite用GDBサーバーをtools/へ展開
    sudo scripts/install_udev.sh        # E2 Liteを一般ユーザーで使えるようにする

GCCはe2 studioと一緒に入ったGNURX 14.2.0.202511を使う。別の場所のものを使う場合は
`local.mk`に`RX_GCC_DIR := /path/to/gcc`と書き、`../.vscode/launch.json`と
`c_cpp_properties.json`のパスも合わせる。

## 使い方 (VS Codeでは`demo`の親フォルダーを開く)

| 操作 | コマンド | VS Code |
| --- | --- | --- |
| ビルド | `make` | Ctrl+Shift+B |
| シミュレータ検証 | `make test-sim` | タスク Test (simulator) |
| 書き込んで動かす | `make run` (Ctrl+Cで終了) | タスク Run (E2 Lite) |
| 書き込みのみ | `make flash` | タスク Flash (E2 Lite) |
| 実機の自動検証 | `make test-hw` | タスク Test (hardware) |
| 実機デバッグ | | F5 → RX65N: E2 Lite |
| 実機なしのデバッグ | | F5 → RX65N: Simulator |

デバッガを切断すると、E2 Liteがつながっている間マイコンは停止したままになる (LEDも消える)。
動かし続けるには`make run`を使う。単体で動かすには、基板の電源を切り、
E2 Liteの平型ケーブルを基板のE1コネクタから抜いて電源を入れる。PC側のUSBだけを抜いても起動しない。

実機デバッグを始めると、リセット直後 (`_reset_handler`、「例外」と表示) で先に止まることがある。
異常ではないので、もう一度F5を押せば`main`へ進む。

基板は専用電源で動かし、E2 LiteはE1/E2 Liteコネクタへつなぐ。SW4は出荷時設定
(1=OFF, 2=OFF, 3=OFF, 4=ON) のシングルチップモードにする。

## デモの動作

- LED0〜3が200ms間隔で順に点灯する
- SW1: パターン切り替え (流れる → 点滅 → 2進カウント)、SW2: 速度、SW3: 一時停止／再開
- USBシリアル (115200 8N1) に起動メッセージを出力する

## 構成

- `src/startup.S`, `src/vectors.c`, `linker/r5f565ne.ld`: 起動処理、ベクタ、メモリ配置
- `src/board.c`: クロック (ICLK 120MHz)、GPIO、CMT0 1ms割り込み、SCI8
- `src/demo.c`, `src/main.c`: デモ本体
- `scripts/e2lite.py`, `scripts/hw.py`: 実機への書き込みと検証
- `scripts/e2lite_launch.gdb`: VS Codeの実機デバッグ用の接続手順
- `include/iodefine.h`: ルネサス提供のレジスタ定義 (BSD-3-Clause)

オプション設定メモリ (0xFE7F5D00〜) には何も書き込まない。
シミュレータには周辺回路がないため、タイマ割り込みの発生や実際のLED点灯は`make test-hw`か目視で確認する。

## 困ったとき

- `can not connect to the emulator`: GDBサーバーを強制終了すると、E2 Liteの排他ロックが
  `/dev/shm`に残ることがある。`scripts/gdbserver.sh`が次の起動時に自動で消す。
- サーバーが残っている場合は`pkill -x e2-server-gdb`で終了させる。
- このGDBサーバーはnon-stopモード専用。`rx-elf-gdb`から手動でつなぐときは、先に
  `set mi-async on`と`set non-stop on`を実行する。
