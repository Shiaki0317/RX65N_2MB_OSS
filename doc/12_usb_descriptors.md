# usb_descriptors.c

[目次](README.md)

`src/usb_descriptors.c`は、**基板がPCにつながったときに送る「自己紹介」のデータ**を書いたファイルです。このデータを**記述子**と呼びます。

PCは記述子を読んで、つながった機器が何かを知り、使うドライバを決めます。シリアルポート、キーボード、USBメモリのどれに見えるかは、ここで決まります。

このファイルがあるのは、デバイスのサンプル8つです (`usb`と`usb_no_rtos`の`cdc_echo`、`cdc_led`、`hid_keyboard`、`msc_ramdisk`)。`host_demo`は、機器の記述子を読む側なので、ありません。

## 1. PCに認識されるまで

| 順番 | PCの質問 | 答える記述子 | 返す関数 |
| --- | --- | --- | --- |
| 1 | 何者ですか | 機器の記述子 | `tud_descriptor_device_cb` |
| 2 | どんな機能がありますか | 構成の記述子 | `tud_descriptor_configuration_cb` |
| 3 | 名前は何ですか | 文字列の記述子 | `tud_descriptor_string_cb` |
| 4 | データの形は (キーボードだけ) | レポート記述子 | `tud_hid_descriptor_report_cb` |

質問の細かい順番と回数は、PCのOSによって違います。関数を呼ぶのはTinyUSBなので、自分では呼びません。最後にPCが「その構成で使います」と伝えると、`app.c`の`tud_mount_cb`が呼ばれます。

## 2. プロジェクトごとの違い

中身は3種類です。FreeRTOSの有無による違いはありません。

| | `cdc_echo`、`cdc_led` | `hid_keyboard` | `msc_ramdisk` |
| --- | --- | --- | --- |
| PCでの見え方 | 仮想シリアルポート | キーボード | USBメモリ |
| ID (`idVendor`:`idProduct`) | `cafe:4001` | `cafe:4002` | `cafe:4003` |
| 製品名 | `RX65N CDC Echo` | `RX65N Keyboard` | `RX65N RAM Disk` |
| シリアル番号 | `0001` | `0001` | `000000000001` |
| インターフェースの数 | 2 | 1 | 1 |
| エンドポイント | `0x81`、`0x02`、`0x82` | `0x81` | `0x01`、`0x81` |
| 構成の記述子の長さ | 75バイト | 34バイト | 32バイト |

`cdc_echo`と`cdc_led`は同じ内容なので、PCからは同じ機器に見えます。

## 3. 記述子の組み立て

```text
機器の記述子          ID、機器の種類、名前の番号
 └ 構成の記述子       電源、インターフェースの数、全体の長さ
    └ インターフェース   機能1つ分 (シリアル、キーボードなど)
       └ エンドポイント    データの出入り口。向き、種類、1回の大きさ
文字列の記述子        メーカー名、製品名、シリアル番号
```

インターフェースとエンドポイントは、別々に送るのではなく、構成の記述子の中に続けて入れます。

### 3.1 機器の記述子 (s_device)

| 項目 | 値 (`cdc_echo`) | 意味 |
| --- | --- | --- |
| `bcdUSB` | `0x0200` | USB 2.0の決まりに沿う |
| `bDeviceClass`など3つ | `MISC`、`COMMON`、`IAD` | 複数のインターフェースを1組で使う。他の2種類では0で、「インターフェースごとに示す」という意味 |
| `bMaxPacketSize0` | 64 | 質問と答えに使う出入り口の、1回の大きさ |
| `idVendor`、`idProduct` | `0xCafe`、`0x4001` | 機器を見分ける番号 |
| `bcdDevice` | `0x0100` | 機器の版。1.00 |
| `iManufacturer`など3つ | 1、2、3 | 文字列の番号 (3.3) |
| `bNumConfigurations` | 1 | 構成の数 |

> **`0xCafe`は学習用の番号です。製品には使えません。** 製品では、USBの規格を管理する団体 (USB-IF) から割り当てられた番号を使います。

### 3.2 構成の記述子 (s_config)

バイトの並びを、TinyUSBのマクロで作ります。例は`cdc_echo`です。

```c
TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_LEN, TUSB_DESC_CONFIG_ATT_SELF_POWERED, 100),
TUD_CDC_DESCRIPTOR(ITF_CDC, STR_CDC, EP_CDC_NOTIFY, 16, EP_CDC_OUT, EP_CDC_IN, 64),
```

1行目は、すべての種類に共通です。

| 引数 | 意味 |
| --- | --- |
| `1` | 構成の番号 |
| `ITF_COUNT` | インターフェースの数 |
| `0` | 構成の名前の番号。0は「なし」 |
| `CONFIG_LEN` | 後に続くものも含めた、全体の長さ |
| `TUSB_DESC_CONFIG_ATT_SELF_POWERED` | 電源をUSBに頼らない |
| `100` | USBから使う電流の上限 (mA) |

2行目が、機能ごとに変わります。

| 種類 | マクロ | 渡すもの |
| --- | --- | --- |
| シリアル | `TUD_CDC_DESCRIPTOR` | インターフェースの番号、名前、通知用の出入り口と大きさ、受信用、送信用、1回の大きさ |
| キーボード | `TUD_HID_DESCRIPTOR` | インターフェースの番号、名前、キーボードであること、レポート記述子の長さ、送信用の出入り口、大きさ、PCが聞きに来る間隔 (10ms) |
| USBメモリ | `TUD_MSC_DESCRIPTOR` | インターフェースの番号、名前、受信用、送信用、1回の大きさ |

**エンドポイントの番号**は、最上位のビットが向きを表します。向きはPCから見て決まっています。

| 番号 | 向き |
| --- | --- |
| `0x81`、`0x82` | IN。基板からPCへ |
| `0x01`、`0x02` | OUT。PCから基板へ |

`0x02`と`0x82`は向きが違うので、別の出入り口です。0番は質問と答えに使うため、選べません。

### 3.3 文字列の記述子 (s_strings)

名前は番号で呼びます。機器の記述子には番号だけが入り、PCが後から「2番の文字列は」と聞きます。

```c
enum { STR_LANG = 0, STR_MAKER, STR_PRODUCT, STR_SERIAL, STR_CDC };
```

0番は特別で、使える言語 (`0x0409` = 英語) を返します。

`tud_descriptor_string_cb`は、文字列をUSBの形 (1文字2バイト、先頭に長さと種類) に直して返します。次の制限があります。

- **31文字までです。** 超えた分は、エラーにならずに切り捨てられます。
- **英数字と記号だけを使ってください。** 1バイトずつ2バイトに広げるだけなので、日本語は正しく送れません。

### 3.4 レポート記述子 (キーボードだけ)

送るデータの形をPCに教えます。`TUD_HID_REPORT_DESC_KEYBOARD()`が作る65バイトで、「修飾キー1バイト、予約1バイト、押しているキー6個」という形を表します。

1バイトずつの意味は、[ステップ6の技術詳細](../usb_tutorial/06_hid_keyboard/03_技術詳細.md)にあります。シリアルの75バイトの意味は、[ステップ3の技術詳細](../usb_tutorial/03_USBの認識/03_技術詳細.md#5-記述子のバイト列u4)にあります。

## 4. 変更するとき

### 4.1 名前とIDを変える

| したいこと | 変える所 |
| --- | --- |
| PCに表示される名前を変える | `s_strings`。USBメモリの製品名は、`app.c`の`tud_msc_inquiry2_cb`にもある。`make test-hw`は製品名も調べるので、`scripts/hw.py`も合わせる |
| IDを変える | `idProduct`。`make test-hw`を使うなら、`scripts/usbhost.py`の`VID, PID`も合わせる |
| 同じ基板を2枚つなぐ | シリアル番号を、基板ごとに違う値にする |

**種類や出入り口を変えたら、`idProduct`も変えることを勧めます。** 同じ番号だと、PCが前に読んだ情報を使い回し、新しい内容に気付かないことがあります。

USBメモリのシリアル番号は、規格により12文字以上の`0`〜`9`と`A`〜`F`にします。

### 4.2 種類を変える

記述子だけを変えても動きません。次の3つをそろえます。

| ファイル | 決めること |
| --- | --- |
| `usb_descriptors.c` | PCに何と名乗るか |
| `include/tusb_config.h` | TinyUSBのどの機能を使うか (`CFG_TUD_CDC`など) |
| `app.c` | データをどう扱うか |

機能のソース (`cdc_device.c`など) を`Makefile`で加えることも必要です。近いサンプルを写して始めるのが確実です。

### 4.3 長さの間違いを防ぐ

`CONFIG_LEN`が実際の長さと違うと、PCは途中で切れたデータか、余分なデータを受け取ります。**今のコードでは、間違えてもビルドは成功します。**

`s_config`の下に次の行を加えると、ビルドの時点で気付けます。今のサンプルには入れていません。

```c
_Static_assert(sizeof(s_config) == CONFIG_LEN, "CONFIG_LEN is wrong");
```

## 5. 間違えたときに起きること

| 間違い | ビルド | 結果 |
| --- | --- | --- |
| `CONFIG_LEN`が違う | 成功 | 認識に失敗するか、一部の機能が使えない (推定) |
| 2つの出入り口に同じ番号を付ける | 成功 | データを正しく送受信できない (推定) |
| 文字列が31文字を超える | 成功 | 31文字で切れる |
| 1章の関数の名前を間違える | エラー `undefined reference` | - |
| `tusb_config.h`で機能を0にしたまま | - | PCが構成を選んだときに失敗し、`tud_mount_cb`が呼ばれない |

## 6. PCで確かめる

Linuxでは、次のコマンドで見られます。例は`cdc_echo`です。

```bash
lsusb -d cafe:4001        # つながっているか
lsusb -v -d cafe:4001     # 記述子の中身。文字列は、sudoを付けないと出ないことがある
sudo dmesg | tail         # 認識のときのエラー
```

基板をつながなくても、ビルドした`.elf`から中身を取り出せます。

```bash
GCC=~/.local/share/renesas/e2_studio/toolchains/gcc-14.2.0.202511-GNURX-ELF/gcc_14.2.0.202511_rx_elf/bin
"$GCC/rx-elf-gdb" -batch -ex 'p sizeof(s_config)' -ex 'p/x s_config' build/cdc_echo.elf
```

`s_config`の3バイト目と4バイト目が、全体の長さです。`cdc_echo`では`0x4b, 0x0`で、75を表します。`sizeof`の値と同じなら、`CONFIG_LEN`は正しく設定されています。

## 7. 参考にした資料

- TinyUSBの[usbd.h](../usb/third_party/tinyusb/src/device/usbd.h) (マクロと関数)、[usbd.c](../usb/third_party/tinyusb/src/device/usbd.c) (質問に答える処理)
- TinyUSBの例と、そこから変えた点: [cdc_echo](../usb/doc/05_実装解説/cdc_echo.md#3-参考にしたもの)、[hid_keyboard](../usb/doc/05_実装解説/hid_keyboard.md#3-参考にしたもの)、[msc_ramdisk](../usb/doc/05_実装解説/msc_ramdisk.md#3-参考にしたもの)
- 認識の流れをやさしく説明したもの: [USB開発の解説書](../usb/doc/01_解説書.md)
- さらに詳しく知りたいとき: USB 2.0の規格書の9章 (機器の記述子など)。この資料を書くときには開いていない

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 2章の違い | 8個の`usb_descriptors.c`を比べた |
| 2章の長さと出入り口 | `usb`の3種類の`.elf`から、記述子のバイト列を取り出した |
| 3.3の31文字 | `usb_no_rtos/cdc_echo`の複製で40文字にし、シミュレータで返す値を読んだ |
| 4.3の検査 | 3種類とも今の値ではエラーにならず、`cdc_echo`の複製で長さを間違えるとエラーになった |
| 5章のビルド結果 | `usb_no_rtos/cdc_echo`の複製で試した。機能を0にした場合は、TinyUSBの処理を読んだだけ |

PCでの認識は、以前に基板で確かめたものです。間違えた記述子を基板で動かしたり、6章の`lsusb`を今回改めて実行したりはしていません。
