# cdc_echo の実装解説

PCから送った文字がそのまま返る、仮想シリアルポートです。[template](../../../template/README.md)にUSBを加えて作りました。使い方は[README](../../cdc_echo/README.md)にあります。

## 1. templateからの差分

| ファイル | 行数 | 変更 |
| --- | --- | --- |
| `Makefile` | +13 / -3 | TinyUSBのソースを加える |
| `include/tusb_config.h` | 新規 17 | TinyUSBの設定 |
| `include/usb_port.h`、`src/usb_port.c` | 新規 6、39 | クロック、端子、割り込みの設定 |
| `src/usb_descriptors.c` | 新規 77 | PCへの自己紹介 (記述子) |
| `src/vectors.c` | +4 / -1 | 185番にUSBの割り込みを登録 |
| `src/app.c` | +52 / -31 | スイッチの処理をなくし、USBのタスクと文字を返す処理を加える |
| `include/app_config.h` | +5 / -8 | LED1の役割、USBのタスクの優先度、起動時の文 |
| `scripts/hw.py`、`scripts/usbhost.py` | +136 / -14、新規 94 | PC側から認識と送受信を調べる検証 |
| `tests/` | +12 / -46 | シミュレータでの検証をUSBに合わせる |

`src/board.c`、`src/main.c`、起動処理、リンカスクリプト、FreeRTOSの設定は変えていません。

## 2. 変更の内容と理由

### 2-1. TinyUSBを加える (Makefile、tusb_config.h)

```make
TUSB_SRCS := tusb.c common/tusb_fifo.c device/usbd.c class/cdc/cdc_device.c \
             portable/renesas/rusb2/dcd_rusb2.c portable/renesas/rusb2/rusb2_common.c
```

```c
#define CFG_TUSB_MCU            OPT_MCU_RX65X       /* マイコンの種類 */
#define CFG_TUSB_OS             OPT_OS_FREERTOS     /* templateのFreeRTOS上で動かす */
#define CFG_TUD_CDC             1                   /* 仮想シリアルポートを1つ */
```

- **なぜTinyUSBか:** RX65Nに対応し、必要なファイルをMakefileに加えるだけで使えます。ルネサスのUSBドライバ (FIT) は設定ツールと組み合わせる使い方が中心で、「GCC + Make」の環境に合わせにくいため選びませんでした。
- **なぜ仮想シリアルポートからか:** LinuxでもWindows 10以降でも標準のドライバで動き、文字を送るだけで結果を確かめられるためです。
- **なぜソースを選んで加えるか:** 使う機能のファイルだけをビルドするためです。別の機器に変えるときも、`cdc_device.c`の1つを入れ替えれば済みます。

### 2-2. USB回路を動かす (usb_port.c)

```c
    SYSTEM.SCKCR2.WORD = 0x0041;        /* USBクロック = PLL 240MHz / 5 = 48MHz */
    /* 省略 */
    MSTP(USB0) = 0;                     /* USB0に動作クロックを供給 */
    /* 省略 */
    MPC.P16PFS.BYTE = 0x11;             /* P16 = USB0_VBUS (接続の検出) */
    /* 省略 */
    ICU.SLIBR185.BYTE = SLI_USB0_USBI0; /* USB0割り込みをベクタ185に割り当て */
    /* 省略 */
    IPR(PERIB, INTB185) = configMAX_SYSCALL_INTERRUPT_PRIORITY;
```

| 設定 | 理由 |
| --- | --- |
| 48MHz | USBの回路に必要な周波数。`template`のPLLは240MHzなので、5で割る |
| P16をVBUS検出にする | PCがつながったことを5Vで知るため |
| 185番に割り当てる | TinyUSBのRX65N用の処理が、185番を許可・禁止する作りのため |
| 優先レベルを4にする | 割り込みの中でFreeRTOSのキューを使うため。4 (`configMAX_SYSCALL_INTERRUPT_PRIORITY`) を超えると異常停止する |

TinyUSBの例は優先レベルが6ですが、そのままでは使えないため変えました。

### 2-3. 切断を補う (usb_port.c)

```c
    tud_int_handler(0);
    /* RX用のドライバは、VBUSが消えても「抜かれた」と通知しないため、ここで補う (tud_umount_cbが呼ばれる) */
    if (USB0.INTSTS0.BIT.VBSTS == 0 && tud_connected()) {
        dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, true);
    }
```

ケーブルを抜いてもLED1が消えなかったため加えました。TinyUSBのドライバは、5Vが消えるとD+のプルアップを切りますが、アプリには知らせません。TinyUSBは変更しない方針なので、割り込みの後に自分で確かめて通知します。

### 2-4. PCへの自己紹介 (usb_descriptors.c)

| 項目 | 値 | 理由 |
| --- | --- | --- |
| クラス | `MISC` / `COMMON` / `IAD` | CDCは2つのインターフェースを1組で使う。組であることをPCに伝えるための決まり |
| ID | `cafe:4001` | TinyUSBの例にならった学習用の番号。製品には使えない |
| エンドポイント | `0x81`、`0x02`、`0x82` | 通知、受信、送信 |
| 電源 | 自己給電 | 基板がUSBの5V以外の電源で動くことを伝えるため (推定) |

### 2-5. 専用のタスクで動かし、文字を返す (app.c)

```c
static void echo(void)
{
    uint8_t buf[64];
    uint32_t n;

    while ((n = tu_min32(tud_cdc_available(), tud_cdc_write_available())) > 0) {
        n = tud_cdc_read(buf, tu_min32(n, sizeof(buf)));
        tud_cdc_write(buf, n);
    }
    tud_cdc_write_flush();
}
```

- **なぜ空きの分だけ読むか:** 先に全部読むと、送信側に入らない文字を捨てることになります。読まずに残せば、受信側がいっぱいになった時点でPCが待ちます。
- **なぜ2か所から呼ぶか:** 文字が届いたとき (`tud_cdc_rx_cb`) だけでは、空き不足で残した文字を処理するきっかけがありません。送り終えたとき (`tud_cdc_tx_complete_cb`) にも呼びます。
- **なぜ専用のタスクか:** `tud_task()`は、出来事がない間は休んで待ちます。LEDの点滅などと分けておけば、互いに止め合いません。
- **なぜ記録を別のシリアルに出すか:** 作っている途中のUSBが動かなくても、G1CUSB0から状況を見られるためです。
- **なぜスイッチの処理をなくしたか:** このサンプルでは使わないためです。`hid_keyboard`で戻しています。

## 3. 参考にしたもの

| 参考元 | 参考にしたこと | 変えたこと |
| --- | --- | --- |
| [hw/bsp/rx/boards/rx65n_target/rx65n_target.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/hw/bsp/rx/boards/rx65n_target/rx65n_target.c) | `SCKCR2`=`0x0041`、P16の設定、割り込み要因の割り当て | 別の基板用なので、USBに関係する設定だけを使った。P16は割り込み入力の設定 (`MPC_PFS_ISEL`) を付けない |
| [hw/bsp/rx/family.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/hw/bsp/rx/family.c) | `MSTP(USB0)`の解除、割り込みから`tud_int_handler`を呼ぶ形 | 優先レベルを6から4に変えた |
| [hw/bsp/rx/family.mk](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/hw/bsp/rx/family.mk) | 必要なソースの一覧 | CDCに必要なものだけにした |
| [src/portable/renesas/rusb2/rusb2_rx.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/portable/renesas/rusb2/rusb2_rx.h) | 185番を使うこと | - |
| [src/portable/renesas/rusb2/dcd_rusb2.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/portable/renesas/rusb2/dcd_rusb2.c) | 5Vが消えたときの動き | 足りない通知を`usb_port.c`で補った |
| [examples/device/cdc_msc/src/usb_descriptors.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/device/cdc_msc/src/usb_descriptors.c) | 記述子の書き方、IADの指定、`0xCafe` | USBメモリの部分を除き、文字列とPIDを変えた |
| [examples/device/cdc_msc/src/tusb_config.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/device/cdc_msc/src/tusb_config.h) | 設定の項目 | マイコンとOSを直接書き、バッファを256バイトにした |
| [examples/device/99-tinyusb-examples.rules](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/device/99-tinyusb-examples.rules) | Linuxでの権限の設定 | - |
| 回路図、`iodefine.h` | [共通の参考元](README.md#5つに共通する参考元)を参照 | - |

`echo`の空きを確かめる処理は、参考元の例にはありません。例は読んだ文字をそのまま書き、書けた数を確かめていません。

## 4. ハードウェアマニュアルとの照合

相手は[Rev.2.40の日本語版](README.md#ハードウェアマニュアルとの照合)です。`usb_port.c`は`cdc_led`と`msc_ramdisk`でも同じなので、この章はそれらにも当てはまります。

### 4-1. 一致したこと

| 設定 | マニュアルの説明 | 場所 |
| --- | --- | --- |
| `SCKCR2 = 0x0041` | `UCK`=`0100b`は5分周。ビット0は1を書く決まり。240MHz ÷ 5 = 48MHz | 9.2.3 (p.314) |
| 48MHzが必要 | USBに供給する`UCLK`は48MHz | 図36.1 (p.1523) |
| `MSTP(USB0) = 0` | リセット後のUSBは止まっている。解除するとレジスタを操作できる | 36.4.1 (p.1630) |
| `P16PFS = 0x11` | P16の`10001b`は`USB0_VBUS`。`ISEL`=0は、`IRQ`の入力として使わないこと | 23.2.3 (p.868〜869) |
| P16の設定の順番 | `PMR`が0のうちに`PFS`を書き、保護を戻してから`PMR`を1にする | 23.4.1 (p.908) |
| `SLIBR185 = 62` | 要因番号62は`USB0`の`USBI0`。144〜207番に割り当てられる | 表15.3 (p.462)、15.2.26 (p.460) |
| `IR`を0にしてから許可する | エッジ検出では、許可の前に`IR`を0にする。185番はエッジ検出 | 15.7.7 (p.498)、表15.5 (p.474) |
| `VBSTS`で切断を調べる | `USB0_VBUS`端子がLowなら0、Highなら1 | 36.2.13 (p.1545) |

TinyUSBが初期化のときに`VBSTS`を読む理由も分かりました。PCにつながった状態で起動すると端子が変化せず、最初の割り込みが起きないためです (36.3.3.7、p.1607)。

### 4-2. 手順が違うこと

| マニュアルの説明 | 今のコード | 影響 |
| --- | --- | --- |
| 選択型割り込みを割り当てた後、`SLIPRCR.WPRC`を1にして書き換えを防ぐ (15.7.7、p.498) | 行っていない。TinyUSBの例は行っている | 割り当ての動作は変わらない。プログラムの誤りで書き換わるのを防げないだけ |
| `VBINT`の割り込みでは、`VBSTS`を何度か読み、同じ値が続くことを確かめる (p.1547) | TinyUSBも`usb_port.c`も1回だけ読む | 5Vが一瞬揺れたときに、切断と判断する可能性がある。VBUSの消失と再接続、ケーブルの抜き差しの試験では問題なし |
| USBの動作を始める前に、`PHYSLEW`に`0x5`を書く (36.2.36、p.1581) | 値は同じだが、TinyUSBは`USBE`を1にした直後に書く | D+をプルアップしてPCに知らせるのは、書いた後。実機の認識は正常 |
