# msc_ramdisk の実装解説

基板の拡張RAM (384KB) を、PCからUSBメモリとして使えるようにしたものです。[cdc_echo](cdc_echo.md)の機器の種類を、CDCからMSCに変えました。使い方は[README](../../msc_ramdisk/README.md)にあります。

## 1. cdc_echoからの差分

| ファイル | 行数 | 変更 |
| --- | --- | --- |
| `src/disk.c`、`include/disk.h` | 新規 119、16 | RAMに作るFAT12のディスクと、その読み書き |
| `src/app.c` | +140 / -17 | PCからの命令への応答、取り出しと入れ直し、LED2 |
| `src/usb_descriptors.c` | +13 / -14 | USBメモリの記述子に変える |
| `include/app_config.h` | +11 / -2 | LED2、SW1、優先度 |
| `include/tusb_config.h` | +2 / -3 | CDCをMSCに変える |
| `Makefile` | +2 / -2 | `cdc_device.c`を`msc_device.c`に変える |
| `scripts/hw.py`、`scripts/usbhost.py` | +188 / -66、+64 / -16 | ファイルの読み書き、取り出し、RAMの中身を調べる |
| `tests/` | +4 / -1 | シミュレータでは、ディスクの初期化を飛ばす |

`usb_port.c`は同じです。

## 2. 変更の内容と理由

### 2-1. RAMをディスクに見せる (disk.c)

```c
static uint8_t s_disk[DISK_BLOCK_COUNT][DISK_BLOCK_SIZE] __attribute__((section(".ram2"), aligned(4)));
```

| ブロック | 内容 |
| --- | --- |
| 0 | ブートセクタ (大きさと配置) |
| 1〜3 | FAT (ファイルの続きの場所) |
| 4〜7 | ルートディレクトリ (ファイル名など) |
| 8〜767 | ファイルの中身 |

- **なぜ拡張RAMか:** 384KBがまるごと使われずに残っていたためです。フラッシュと違い、書き換え回数や消去の手順を考えずに済みます (推定)。その代わり、リセットすると消えます。
- **なぜFAT12か:** FATの種類はクラスタの数で決まり、4085未満はFAT12です。この大きさで1クラスタ=512バイトにすると、760個です。
- **なぜプログラムが初期化するか:** フォーマット済みに見せれば、PCにつないですぐ使えるためです。拡張RAMは起動時に0にならないので、最初に全体を消します。
- **なぜ`_Static_assert`を使うか:** 大きさを変えてFATが足りなくなったとき、動かしてからではなくビルドで気付くためです。

### 2-2. 範囲の外を触らない (disk.c)

```c
    if (block >= DISK_BLOCK_COUNT || offset > sizeof(s_disk) - block * DISK_BLOCK_SIZE ||
        size > sizeof(s_disk) - block * DISK_BLOCK_SIZE - offset) {
        return NULL;
    }
```

場所と大きさはPCが決めるので、そのまま信用しません。足し算ではなく引き算で比べ、大きな値での桁あふれを避けています。外れていれば、PCに読み書きのエラーを返します。

### 2-3. 取り出しと入れ直し (app.c)

```c
    case DISK_EJECTED:
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);      /* ディスクが入っていない */
        return false;
    case DISK_LOADED:
        s_disk_state = DISK_READY;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00); /* ディスクが入れ替わった */
        return false;
```

- **なぜ3つの状態か:** 取り出した後に「使える」と答えるだけでは、PCが前の情報を使い続けるおそれがあります。`DISK_LOADED`で一度だけ「入れ替わった」と伝え、読み直してもらいます。
- **なぜLED1を取り出しで消すか:** 取り出してもUSBの接続は続くので、最初の作りではLED1が点いたままでした。抜いてよい目印になるよう変えました。
- **なぜSW1を使うか:** ケーブルを挿し直さずに、もう一度使えるようにするためです。使用中に押しても何も起きません。

### 2-4. 読み書きをLEDで見せる (app.c)

1回の読み書きは数msで終わり、点灯しても目に見えません。専用の`access_task`が、最後の読み書きから100ms後まで点けておきます。コールバック関数の中で待つとUSBが止まるため、合図 (`xTaskNotifyGive`) だけを送ります。

### 2-5. そのほか

| 変更 | 理由 |
| --- | --- |
| `CFG_TUD_MSC_EP_BUFSIZE`を4096にする | 1回に受け渡す量が大きいほど速い。例は512 |
| シリアル番号を12文字にする | USBメモリの規格では、12文字以上の0〜9とA〜F |
| `idProduct`を`4003`にする | PCが他のサンプルの情報を使い回すのを避ける |
| `SYNCHRONIZE CACHE` (`0x35`) に成功と答える | 「書き残しを保存せよ」という命令。すぐRAMに書いているので、することがない |
| シミュレータで`disk_format`を飛ばす | シミュレータには拡張RAMがなく、書くと例外になる |

## 3. 参考にしたもの

| 参考元 | 参考にしたこと | 変えたこと |
| --- | --- | --- |
| [examples/device/cdc_msc/src/msc_disk.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/device/cdc_msc/src/msc_disk.c) | RAMディスクの作り、FAT12の先頭の値、`tud_msc_`関数、取り出し後の`0x3A`の応答 | 8KBから384KBに広げ、値の並びではなく関数で作る。「入れ替わった」の応答と入れ直しを加えた |
| [src/class/msc/msc_device.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/class/msc/msc_device.h)、[src/class/msc/msc_device.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/class/msc/msc_device.c) | 書くべきコールバックと、戻り値の意味 | - |
| [src/device/usbd.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/device/usbd.h) | `TUD_MSC_DESCRIPTOR`の使い方 | - |
| `template`の`src/app.c`、リンカスクリプト | `switch_task`、拡張RAMの区画`.ram2` | スイッチはSW1だけを見る |

FATとUSBメモリの規格書を直接読んだ記録はありません。ディスクの構造は、PCでの読み書きと検査ツール`fsck.vfat`で確かめました。

## 4. ハードウェアマニュアルとの照合

USBの設定は`cdc_echo`と同じコードなので、[cdc_echo.md の4章](cdc_echo.md#4-ハードウェアマニュアルとの照合)がそのまま当てはまります。このサンプルで加えた処理は、USBのレジスタを直接操作しません。
