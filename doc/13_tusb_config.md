# tusb_config.h

[目次](README.md)

`include/tusb_config.h`は、**TinyUSBの設定を書くファイル**です。どのマイコンで動かすか、どの機能を使うか、メモリをどれだけ使うかを決めます。

`#define`だけのファイルで、処理は書きません。USBのサンプル10個 (`usb`の5つと`usb_no_rtos`の5つ) にあります。

## 1. 読み込まれる仕組み

TinyUSBは多くのマイコンと機能に対応しています。使うものを、コンパイルのときにこのファイルで選びます。

```text
tusb.h → tusb_option.h → tusb_config.h  (自分の設定)
                       → 書かなかった項目に、TinyUSBが標準の値を入れる
```

- **ファイル名は変えられません。** TinyUSBが`#include "tusb_config.h"`と書いているためです。`Makefile`の`-Iinclude`で、`include`フォルダから見つかります。
- **TinyUSB本体にも効きます。** 自分のコードだけでなく、TinyUSBのソースも同じ設定でコンパイルされます。
- **変えたら`make`だけで反映されます。** 関係するファイルは、自動でコンパイルし直されます。

名前の先頭で、効く範囲が分かります。

| 先頭 | 範囲 |
| --- | --- |
| `CFG_TUSB_` | 全体 |
| `CFG_TUD_` | デバイス機能 (PCにつながれる側)。Dはdevice |
| `CFG_TUH_` | ホスト機能 (機器をつなぐ側)。Hはhost |

## 2. プロジェクトごとの違い

機能で4種類、FreeRTOSの有無で2種類あり、組み合わせると8種類です。

| 種類 | プロジェクト | 機能の設定 |
| --- | --- | --- |
| シリアル | `cdc_echo`、`cdc_led` (同じ内容) | `CFG_TUD_CDC` |
| キーボード | `hid_keyboard` | `CFG_TUD_HID` |
| USBメモリ | `msc_ramdisk` | `CFG_TUD_MSC` |
| ホスト | `host_demo` | `CFG_TUH_HUB`、`CFG_TUH_HID`、`CFG_TUH_MSC` |

`usb`と`usb_no_rtos`の違いは、`CFG_TUSB_OS`の1行だけです。

## 3. 設定の意味

「標準の値」は、その行を書かなかったときにTinyUSBが使う値です。

### 3.1 全体の設定

| 名前 | 値 | 標準の値 | 意味 |
| --- | --- | --- | --- |
| `CFG_TUSB_MCU` | `OPT_MCU_RX65X` | なし。必ず書く | マイコンの種類。USB回路のソースと、割り込みの番号 (185) が決まる |
| `CFG_TUSB_OS` | `usb`は`OPT_OS_FREERTOS`、`usb_no_rtos`は`OPT_OS_NONE` | `OPT_OS_NONE` | 出来事をためるキューや、待つ方法に、何を使うか |
| `CFG_TUSB_DEBUG` | 0 | 0 | TinyUSBの動作記録の量。0は出さない (6章) |

**`CFG_TUSB_OS`は、`main.c`や`app.c`の作りと必ず合わせます。** `OPT_OS_FREERTOS`では、`tud_task()`は出来事が起きるまで待ちます。`OPT_OS_NONE`では、することがなければすぐ戻ります。

### 3.2 デバイスの共通設定

| 名前 | 値 | 標準の値 | 意味 |
| --- | --- | --- | --- |
| `CFG_TUD_ENABLED` | 1 | 0 | デバイス機能を使う |
| `CFG_TUD_MAX_SPEED` | `OPT_MODE_FULL_SPEED` | マイコンの上限 | 速さの上限。RX65Nはフルスピード (12Mbps) まで |
| `CFG_TUD_ENDPOINT0_SIZE` | 64 | 64 | PCの質問に答える出入り口 (0番) の、1回の大きさ |

`CFG_TUD_ENDPOINT0_SIZE`は、`usb_descriptors.c`の`bMaxPacketSize0`でも使います。1か所を変えれば両方に伝わります。

### 3.3 デバイスの機能

`CFG_TUD_CDC`、`CFG_TUD_HID`、`CFG_TUD_MSC`の値は、「使う・使わない」だけでなく**個数**です。サンプルではどれも1です。書かなければ0で、その機能はコンパイルされません。

| 名前 | 値 | 標準の値 | 意味 |
| --- | --- | --- | --- |
| `CFG_TUD_CDC_RX_BUFSIZE` | 256 | 64 | PCから届いた文字を、`tud_cdc_read`で読むまでためる量 |
| `CFG_TUD_CDC_TX_BUFSIZE` | 256 | 64 | `tud_cdc_write`で書いた文字を、送り終えるまでためる量 |
| `CFG_TUD_HID_EP_BUFSIZE` | 8 | 64 | 1回に送る情報の最大の量。キーボードは8バイト。記述子でも、出入り口の大きさとして使う |
| `CFG_TUD_MSC_EP_BUFSIZE` | 4096 | なし。必ず書く | `app.c`の読み書きの関数に、1回で渡す最大の量 |

`CFG_TUD_MSC_EP_BUFSIZE`は、大きいほど関数を呼ぶ回数が減って速くなります。64の倍数で、65472以下にします。ディスクの1区画 (512バイト) の倍数にすると扱いやすくなります。

### 3.4 ホストの設定

| 名前 | 値 | 標準の値 | 意味 |
| --- | --- | --- | --- |
| `CFG_TUH_ENABLED` | 1 | 0 | ホスト機能を使う |
| `CFG_TUH_MAX_SPEED` | `OPT_MODE_FULL_SPEED` | マイコンの上限 | 速さの上限 |
| `CFG_TUH_DEVICE_MAX` | 2 | 1 | 同時に使える機器の台数。ハブは数えない |
| `CFG_TUH_HUB` | 1 | 0 | 使えるハブの台数 |
| `CFG_TUH_ENUMERATION_BUFSIZE` | 1024 | 256 | 機器の自己紹介 (構成の記述子) を受け取る場所。これより長い機器は認識されない |
| `CFG_TUH_CONTROL_TIMEOUT_MS` | 1000 | 5000 | 質問に答えない機器を待つ時間 (ms)。待つ間は、次の機器を認識できない |
| `CFG_TUH_HID` | 4 | 0 | キーボードなどの、インターフェースの合計。1台で2つ以上使う機器がある |
| `CFG_TUH_MSC` | 1 | 0 | USBメモリの機能を使う |

**`CFG_TUH_DEVICE_MAX`と`CFG_TUH_HUB`の合計は、5以下にします。** RX65NのUSB回路が、機器の番号 (アドレス) を5までしか扱えないためです。

`CFG_TUH_HUB`は1のままにしてください。RX65NのUSB回路が対応するのは、ハブ1段までです。`usb_port.c`も、ハブが1台の前提で作られています。

値を決めた経緯は、[host_demoの実装解説](../usb/doc/05_実装解説/host_demo.md#2-1-ホスト機能に変える-makefiletusb_configh)にあります。

## 4. メモリへの影響

値を増やすと、その分のRAMを最初から確保します。使わなくても減りません。次は`usb_no_rtos`で値を変えて測った結果です。

| 変更 | RAMの増減 |
| --- | --- |
| `CFG_TUD_CDC_RX_BUFSIZE`を256から1024に | +768バイト (増やした量と同じ) |
| `CFG_TUD_CDC`を1から2に | +580バイト |
| `CFG_TUD_MSC_EP_BUFSIZE`を4096から8192に | +4096バイト (増やした量と同じ) |
| `CFG_TUH_DEVICE_MAX`を2から4に | +448バイト (1台224バイト) |
| `CFG_TUH_HID`を4から1に | -424バイト |
| `CFG_TUH_ENUMERATION_BUFSIZE`を1024から256に | -768バイト (減らした量と同じ) |
| `CFG_TUH_HUB`を1から0に | -184バイト。プログラムも3184バイト減る |

合計は、`make`の最後に出る表で確かめられます。

## 5. 変更するとき

### 5.1 よくある変更

| したいこと | 変える所 |
| --- | --- |
| まとめて届く文字を多くためる | `CFG_TUD_CDC_RX_BUFSIZE`、`CFG_TUD_CDC_TX_BUFSIZE` |
| 長い自己紹介を送る機器を使う | `CFG_TUH_ENUMERATION_BUFSIZE` |
| ハブの先で、機器を3台か4台使う | `CFG_TUH_DEVICE_MAX`。使えるキーボードの数は`CFG_TUH_HID`でも決まる |

### 5.2 機能を変える、加える

**このファイルだけを変えても、機能は増えません。** 次の4つをそろえます。

| ファイル | 変えること |
| --- | --- |
| `include/tusb_config.h` | 機能の個数を1以上にする |
| `Makefile` | `TUSB_SRCS`に、その機能のソース (`class/hid/hid_device.c`など) を加える |
| `src/usb_descriptors.c` | PCへの自己紹介に加える ([説明](12_usb_descriptors.md#42-種類を変える)) |
| `src/app.c` | データを扱う関数を書く |

### 5.3 設定できる項目を探す

すべての項目は、TinyUSBの次のファイルにあります。`#ifndef CFG_...`で始まる所が、自分で変えられる項目と標準の値です。

| 項目 | ファイル |
| --- | --- |
| 全体、デバイスとホストの共通部分 | [tusb_option.h](../usb/third_party/tinyusb/src/tusb_option.h) |
| 機能ごと | [cdc_device.h](../usb/third_party/tinyusb/src/class/cdc/cdc_device.h)、[hid_device.h](../usb/third_party/tinyusb/src/class/hid/hid_device.h)、[msc_device.h](../usb/third_party/tinyusb/src/class/msc/msc_device.h)、[hid_host.h](../usb/third_party/tinyusb/src/class/hid/hid_host.h)、[msc_host.h](../usb/third_party/tinyusb/src/class/msc/msc_host.h) |

値を変えるときは、TinyUSBのファイルではなく、`tusb_config.h`に`#define`を加えます。

## 6. TinyUSBの動作記録を見る

`CFG_TUSB_DEBUG`を上げると、TinyUSBが何をしているかを文字で出します。

| 値 | 出る内容 |
| --- | --- |
| 1 | エラー |
| 2 | 1に加えて、認識の流れなど |
| 3 | さらに細かい内容 |

**数字を変えるだけでは、ビルドが失敗します** (``undefined reference to `end'``)。標準の出力先が`printf`で、このプロジェクトには用意がないためです。`usb_no_rtos`では、次のように出力先を`app_log`にします。

`include/tusb_config.h`の`CFG_TUSB_DEBUG`の行を、次の2行に変えます。

```c
#define CFG_TUSB_DEBUG          2
#define CFG_TUSB_DEBUG_PRINTF   usb_log
```

`src/app.c`の最後に加えます。

```c
#include <stdarg.h>
#include <stdio.h>

int usb_log(const char *format, ...)
{
    char text[96];
    va_list args;
    int len;

    va_start(args, format);
    len = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    app_log(text);
    return len;
}

/* vsnprintfが求める関数。動的なメモリは使わせない */
void *sbrk(int size)
{
    (void)size;
    return (void *)-1;
}
```

シリアルに、次のような行が出ます。

```text
USBD init on controller 0, speed = Full
CDC init
```

- プログラムが約26KB、RAMが約2KB増えます。**調べ終わったら元に戻してください。**
- **値は、デバイスでは2まで、`host_demo`では1までにします。** それより上げると、割り込みの中からも記録を出します。`app_log`は、割り込みの中で使えるように作られていません。
- 記録をためる場所 (`LOG_BUFFER_BYTES`、`cdc_echo`では256文字) に入らない行は、捨てられます。足りなければ増やします。
- **FreeRTOSを使う`usb`では、このままでは使えません。** `usb`の`app_log`は文字を写さず、置き場所だけを覚えます。そのため、`usb_log`が終わると中身が壊れます。

## 7. 間違えたときに起きること

**特に注意が必要なのは、ビルドが成功する間違いです。**

| 間違い | ビルド | 結果 |
| --- | --- | --- |
| 名前の打ち間違い (`RX_BUFFSIZE`など) | 成功。警告も出ない | その行は無視され、標準の値になる |
| `usb`で`CFG_TUSB_OS`を`OPT_OS_NONE`にする、または書かない | 成功。警告も出ない | `usb_task`が待たずに回り続け、優先度の低いタスクが動かない。`make test-sim`は「時間内に終わりません」で失敗する |
| `CFG_TUD_HID_EP_BUFSIZE`が8より小さい | 成功 | キーの情報が入らず、送れない (推定) |
| `CFG_TUD_CDC`などの個数が、記述子より少ない | 成功 | PCが構成を選んだときに失敗する (推定) |
| `CFG_TUH_ENUMERATION_BUFSIZE`が足りない | 成功 | その機器だけ認識されない |
| `usb_no_rtos`で`OPT_OS_FREERTOS`にする | エラー `FreeRTOS.h: No such file or directory` (日本語で出ることもある) | - |
| `CFG_TUSB_MCU`を書かない、または`OPT_MCU_RX65N`のように間違える | 警告の後、エラー `undefined reference to 'dcd_...'` | - |
| `CFG_TUD_ENABLED`を0にする、または書かない | エラー `implicit declaration of function` | - |
| 使っている機能を0にする | エラー | - |
| `CFG_TUD_MSC_EP_BUFSIZE`が64の倍数でない | エラー `must be a multiple of the bulk packet size` | - |
| `Makefile`にソースを加えずに、機能を有効にする | エラー `undefined reference` | - |

マイコンの正しい名前は、`RX65N`ではなく`OPT_MCU_RX65X`です。

打ち間違いは、設定が効いたかを直接調べると見つかります。次は、ためる場所の実際の大きさを表示します。

```bash
GCC=~/.local/share/renesas/e2_studio/toolchains/gcc-14.2.0.202511-GNURX-ELF/gcc_14.2.0.202511_rx_elf/bin
"$GCC/rx-elf-gdb" -batch -ex 'p sizeof(_cdcd_itf[0].rx_ff_buf)' build/cdc_echo.elf
```

`cdc_echo`では`$1 = 256`と出ます。

## 8. 参考にした資料

- TinyUSBの[tusb_option.h](../usb/third_party/tinyusb/src/tusb_option.h) (読み込み方と標準の値)、[tusb_mcu.h](../usb/third_party/tinyusb/src/common/tusb_mcu.h) (マイコンごとの違い)、[tusb_debug.h](../usb/third_party/tinyusb/src/common/tusb_debug.h) (動作記録)
- 各機能の設定: 5.3の表のファイル
- アドレスの上限: [hcd_rusb2.c](../usb/third_party/tinyusb/src/portable/renesas/rusb2/hcd_rusb2.c)
- ハブが1段までであること: [host_demoの実装解説](../usb/doc/05_実装解説/host_demo.md#5-ハードウェアマニュアルとの照合) (RX65Nのハードウェアマニュアルの表36.1)

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 2章の違い | 10個の`tusb_config.h`を比べた |
| 3章の標準の値 | TinyUSBのソースを読んだ |
| 4章の増減 | 値を1つずつ変えた複製をビルドし、大きさを比べた |
| 6章の動作記録 | `usb_no_rtos/cdc_echo`の複製をシミュレータで動かし、出力を見た |
| 7章のビルド結果 | 複製で1つずつ試した |
| 7章の`CFG_TUSB_OS`の間違い | `usb/cdc_echo`の複製で`make test-sim`を実行した |

この資料のために基板は動かしていません。6章を、`cdc_echo`以外のサンプルや、PCにつないだ状態では試していません。機器を3台以上つなぐ設定は、ビルドできることだけを確かめました。「(推定)」と、`CFG_TUH_ENUMERATION_BUFSIZE`を256にしたときの動作は、TinyUSBのソースから判断しました。512では足りない機器があることは、以前に基板で確かめています。
