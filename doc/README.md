# 全プロジェクト共通の仕組み

`demo`、`rtos`、`template`、`usb`、`usb_no_rtos`の14プロジェクトは、LEDやUSBなどの動作は違っても、ビルド、起動、デバッグの仕組みは共通です。その共通部分をまとめています。C言語が読める人向けです。

| 資料 | 対象のファイル | 分かること |
| --- | --- | --- |
| [01_Makefile.md](01_Makefile.md) | `Makefile` | コマンド、コンパイルの指定、ファイルの増やし方 |
| [02_リンカスクリプト.md](02_リンカスクリプト.md) | `linker/r5f565ne.ld` | プログラムと変数を置く番地 |
| [03_startup.md](03_startup.md) | `src/startup.S` | 電源投入から`main`までの処理 |
| [04_デバッガの設定.md](04_デバッガの設定.md) | `.vscode/`、`scripts/gdbserver.sh`など | E2 Liteへの接続とF5デバッグ |
| [05_デバッグ用スクリプト.md](05_デバッグ用スクリプト.md) | `scripts/`、`tests/` | 書き込み、実機の検証、シミュレータの検証 |
| [06_起動番地.md](06_起動番地.md) | `src/vectors.c`、`linker/r5f565ne.ld` | 電源投入時にCPUが見る番地と、プログラムが始まる番地 |
| [07_vectors.md](07_vectors.md) | `src/vectors.c` | 例外と割り込みの表、割り込みの追加、想定外の割り込みで止まったときの調べ方 |
| [08_board.md](08_board.md) | `src/board.c`、`include/board.h` | クロック、LED、スイッチ、タイマ、シリアルの初期化と、使える関数 |
| [09_main.md](09_main.md) | `src/main.c` | 準備の順番、処理の動かし始め方、異常停止とその理由の調べ方 |
| [10_app.md](10_app.md) | `src/app.c`、`include/app.h` | 自分の処理の書き方、FreeRTOSの有無による違い、スイッチ、記録、USBの共通の作り |
| [11_usb_port.md](11_usb_port.md) | `src/usb_port.c`、`include/usb_port.h` | USB回路の準備、割り込み、TinyUSBに足りない処理。USBのサンプルだけ |
| [12_usb_descriptors.md](12_usb_descriptors.md) | `src/usb_descriptors.c` | PCに送る自己紹介のデータ、名前とIDの変え方。USBデバイスのサンプルだけ |
| [13_tusb_config.md](13_tusb_config.md) | `include/tusb_config.h` | TinyUSBの設定の意味、メモリへの影響、動作記録の見方。USBのサンプルだけ |
| [14_FreeRTOS.md](14_FreeRTOS.md) | `include/FreeRTOSConfig.h`、`third_party/FreeRTOS-Kernel/` | FreeRTOSの設定の意味、基板とのつなぎ方、割り込みやタスクどうしのやり取り、スタックの調べ方。FreeRTOSを使う7プロジェクトだけ |

## 全体のつながり

```text
src/*.c、startup.S ──コンパイル──→ build/*.o
                                      │  linker/r5f565ne.ld (番地を決める)
                                      ▼
                                 build/〜.elf ──→ build/〜.mot
                                      │
          ┌───────────────────────────┼──────────────────────────┐
          ▼                           ▼                          ▼
   make test-sim               make run、test-hw            VS CodeのF5
   sim.sh + tests/*.gdb        hw.py + e2lite.py            launch.json
          │                           └────────────┬─────────────┘
          ▼                                        ▼
   GDB内蔵シミュレータ                  gdbserver.sh → E2 Lite → 基板
```

どの道でも、使うのは同じ`.elf`です。

## 共通のファイルと、違いがあるファイル

各プロジェクトを単独で写して使えるように、共通のファイルも1つにまとめず、それぞれのフォルダに置いています。

| ファイル | 14プロジェクトでの違い |
| --- | --- |
| `linker/r5f565ne.ld` | なし |
| `scripts/gdbserver.sh`、`setup_debugger.sh`、`install_udev.sh` | なし |
| `src/startup.S` | 割り込みを許可する場所を書いたコメントだけ。命令は同じ |
| `src/vectors.c` | 割り込みの表に登録した関数と、`default_handler`の中身。例外の表は同じ ([一覧](07_vectors.md#2-プロジェクトごとの違い)) |
| `src/board.c`、`include/board.h` | 4種類ある。クロックと端子の設定は同じで、タイマ、LEDの操作、シリアルの送り方が違う ([一覧](08_board.md#2-プロジェクトごとの違い)) |
| `src/main.c` | 4種類ある。FreeRTOSの有無と、処理を書く場所が違う ([一覧](09_main.md#1-プロジェクトごとの違い)) |
| `src/app.c` | `demo`と`rtos`にはない。12プロジェクトですべて違うが、作り方は共通 ([一覧](10_app.md#1-プロジェクトごとの違い)) |
| `src/usb_port.c` | USBの10個だけにある。デバイスかホストかと、FreeRTOSの有無で6種類 ([一覧](11_usb_port.md#2-プロジェクトごとの違い)) |
| `src/usb_descriptors.c` | USBデバイスの8個だけにある。シリアル、キーボード、USBメモリの3種類 ([一覧](12_usb_descriptors.md#2-プロジェクトごとの違い)) |
| `include/tusb_config.h` | USBの10個だけにある。使う機能の4種類と、FreeRTOSの有無で8種類 ([一覧](13_tusb_config.md#2-プロジェクトごとの違い)) |
| `include/FreeRTOSConfig.h`、`third_party/FreeRTOS-Kernel/` | FreeRTOSを使う7個だけにある。内容は同じ ([説明](14_FreeRTOS.md)) |
| `scripts/e2lite.py`、`e2lite_launch.gdb` | `demo`だけ、呼び出し元をたどる上限 (`set backtrace limit 20`) がない |
| `Makefile` | `TARGET`、FreeRTOSとTinyUSBの有無、シミュレータのコマンド |
| `scripts/sim.sh`、`tests/sim.gdb` | FreeRTOSの有無で、時間の進め方が違う。`demo`と`rtos`は`sim_test.sh`を使う |
| `scripts/hw.py`、`tests/sim.expected` | プロジェクトごとに違う。検証する内容そのもの |

**共通のファイルを1か所で直しても、他には伝わりません。** 直したら全部に写し、同じになったかを`OSS`フォルダで確かめます。

```bash
md5sum */linker/r5f565ne.ld usb*/*/linker/r5f565ne.ld | awk '{print $1}' | sort | uniq -c
```

1行だけ表示されれば、すべて同じです。

## 関連する資料

| 知りたいこと | 資料 |
| --- | --- |
| 環境の作り方、接続できないときの対処 | [環境構築手順](../demo/doc/01_環境構築手順.md) |
| `main`より後の流れ、クロックの設定 | [起動処理の解説](../template/doc/起動処理の解説.md) |
| 周辺回路を、なぜその値に設定したか | [ハードウェア設定の解説](../template/doc/ハードウェア設定の解説.md) |
| 順を追って手を動かす学び方 | [USBチュートリアル](../usb_tutorial/README.md) |

## 確認方法

2026-12-30に、14プロジェクトのファイルを比べて共通の範囲を調べました。番地と大きさは、同じ日の`demo`のビルド結果です。推定を含む説明には「(推定)」と付けています。
