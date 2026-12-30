# RSK+ RX65N-2MB 開発環境ドキュメント

Renesas Starter Kit+ for RX65N-2MB のプログラムを、GCC for RX、Make、VS Code、E2 Liteで開発するための資料です。

| 文書 | 内容 | 読む場面 |
| --- | --- | --- |
| [01_環境構築手順.md](01_環境構築手順.md) | 環境を作る手順、構築時に起きた問題、FreeRTOSとTinyUSBの版 | 別のPCで環境を作るとき、設定の理由を知りたいとき、FreeRTOSやTinyUSBの版を変えるとき |
| [02_動作確認手順書.md](02_動作確認手順書.md) | 動作確認の手順、合格基準、これまでの結果 | プログラムを変更した後、環境を作った後 |
| [03_フォルダ構成.md](03_フォルダ構成.md) | フォルダ構成と各ファイルの内容 | どのファイルを変更すればよいか調べるとき |

日常の操作だけを知りたい場合は [demo/README.md](../README.md) を見てください。

## 対象の構成

| 項目 | 内容 |
| --- | --- |
| ボード | Renesas Starter Kit+ for RX65N-2MB |
| マイコン | R5F565NEDDFC (RXv2コア、ROM 2MB、RAM 256KB + 384KB) |
| エミュレータ | E2 Lite |
| PC | Ubuntu 26.04 (x86_64) |
| コンパイラ | GCC for Renesas RX 14.2.0.202511-GNURX |
| ビルド / エディタ | GNU Make / VS Code + C/C++拡張 (ms-vscode.cpptools) |

文書の内容は2026-12-26時点のものです。
