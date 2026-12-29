# 第三者のソフトウェアのライセンス

このリポジトリが含む、または参照している第三者のソフトウェアの一覧です。これら以外の部分には、[LICENSE](LICENSE) (MIT) が適用されます。

| ソフトウェア | 場所 | ライセンス | 全文 |
| --- | --- | --- | --- |
| RX65N レジスタ定義 (ルネサス エレクトロニクス) | 各プロジェクトの`include/iodefine.h` | BSD-3-Clause | [下記](#iodefineh-bsd-3-clause) |
| FreeRTOSカーネル | `rtos`、`template`、`usb`の各プロジェクトの`third_party/FreeRTOS-Kernel/` | MIT | 各フォルダの`LICENSE.md` (例: [template](template/third_party/FreeRTOS-Kernel/LICENSE.md)) |
| TinyUSB | `usb`の各プロジェクトの`third_party/tinyusb/` (サブモジュール) | MIT | [公式リポジトリのLICENSE](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/LICENSE) |

ビルドした実行ファイルを配布する場合は、組み込まれているソフトウェアの著作権表示とライセンスの全文を、付属文書などに載せてください。

## iodefine.h (BSD-3-Clause)

入手元: [renesas/rx-driver-package](https://github.com/renesas/rx-driver-package)のRX65N用ファイル (GCC向け)。内容は変更していません。

```text
Copyright (c) 2015(2016-2025) Renesas Electronics Corporation and/or its affiliates

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA,
OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
OF SUCH DAMAGE.
```
