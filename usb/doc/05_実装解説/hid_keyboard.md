# hid_keyboard の実装解説

SW1で`a`、SW2でBackSpace、SW3で改行をPCに入力するキーボードです。[cdc_echo](cdc_echo.md)の機器の種類を、CDCからHIDに変えました。使い方は[README](../../hid_keyboard/README.md)にあります。

## 1. cdc_echoからの差分

| ファイル | 行数 | 変更 |
| --- | --- | --- |
| `src/app.c` | +122 / -24 | CDCの処理をなくし、スイッチ、キーの送信、自動再接続を加える |
| `src/usb_descriptors.c` | +23 / -14 | キーボードの記述子に変える |
| `src/usb_port.c`、`include/usb_port.h` | +26、+7 | 5Vの確認、切り離し、つなぎ直しの関数を加える |
| `include/app_config.h` | +16 / -2 | キーの割り当て、再接続の時間、スイッチの時間、優先度 |
| `include/tusb_config.h` | +2 / -3 | CDCをHIDに変える |
| `Makefile` | +2 / -2 | `cdc_device.c`を`hid_device.c`に変える |
| `scripts/hw.py`、`scripts/usbhost.py` | +133 / -70、+11 / -16 | キーの情報と再接続を調べる |
| `tests/sim.expected` | +1 / -1 | 起動時の文 |

## 2. 変更の内容と理由

### 2-1. キーボードとして名乗る (usb_descriptors.c)

```c
static const uint8_t s_report[] = { TUD_HID_REPORT_DESC_KEYBOARD() };
```

| 項目 | 値 | 理由 |
| --- | --- | --- |
| クラス | 0 | HIDでは、種類をインターフェースごとに示す |
| ID | `cafe:4002` | `cdc_echo`と同じ番号だと、PCが前の機器の情報を使い回すことがある |
| プロトコル | `HID_ITF_PROTOCOL_KEYBOARD` | 標準のキーボードとして扱ってもらう |
| 送る大きさ | 8バイト | 修飾キー1、予約1、押しているキー6 |
| 間隔 | 10ms | PCが聞きに来る間隔。TinyUSBの例と同じ |

### 2-2. 「離した」を必ず伝える (app.c)

```c
        if (!usb_watch(stable) || !tud_mounted()) {
            sent = 0;                           /* 切断されると、PCはキーが離されたとみなす */
        } else if (stable != sent && send_keys(stable)) {
            sent = stable;                      /* 送れるまで毎回試すので、「離した」が伝わらないことはない */
        }
```

`template`の`switch_task`は、押した瞬間と離した瞬間に1回だけ処理を呼びます。キーボードでこの形にすると、送れなかったときに「離した」が伝わらず、文字が止まらなくなります。そこで、PCに最後に伝えた状態 (`sent`) と今の状態を比べ、違う間は5msごとに送り直す形にしました。チャタリングを除く部分は`template`と同じ考え方です。

### 2-3. 自動でつなぎ直す (app.c、usb_port.c)

```c
        /* 送った情報をPCが受け取りに来ない。PCがスリープ中なら正常なので数えない */
        blocked = !tud_suspended() && !tud_hid_ready();
    } else {
        wanted = usb_port_powered() && (wanted || held != 0);
        blocked = wanted;
    }
```

- **なぜ必要か:** PCへの登録が通信エラー (`error -71`) で失敗し、キーを押しても何も入力されないことがありました。原因は特定できていません。そこで、送れない状態が2秒続いたら0.5秒切り離し、ケーブルの抜き差しと同じ効果を出します。
- **なぜスリープ中と、5Vがないときは数えないか:** どちらも、送れないのが正常なためです。
- **なぜ押したキーを後から入力しないか:** 使う人が別の画面に移っているかもしれず、意図しない場所に入力されるのを防ぐためです。

```c
void usb_port_detach(void)
{
    taskENTER_CRITICAL();
    (void)tud_disconnect();
    taskEXIT_CRITICAL();
    if (tud_connected()) {              /* 自分で切り離したことは通知されないため、ここで補う */
        dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, false);
    }
}
```

切り離しに使う`SYSCFG`レジスタは割り込みの中でも書き換えられるので、操作の間は割り込みを止めます。

> `error -71`は再現できていないため、本物のエラーから復帰するかは未確認です。デバッガで作った2種類の不調からは復帰しました。

### 2-4. キーを差し替えられるようにする (app.c)

```c
volatile uint8_t g_keys[] = { KEY_SW1, KEY_SW2, KEY_SW3 };  /* make test-hwは文字が入力されないコードに替える */
```

自動検証では、開いているウィンドウに文字が入ると困ります。デバッガからPCが無視するコード (`0x01`) に差し替えられるよう、書き換えられる変数にしました。

### 2-5. そのほか

- **優先度:** USBを4、スイッチを3にしました。USBの処理が、スイッチの確認に待たされないようにするためです (推定)。
- **SW2の割り当て:** 一度は「日本語入力オン→`a`→オフ」を順に送って`あ`を入力する作りにしましたが、BackSpaceに変えるときに処理ごと削除しました。キーボードが送れるのは文字ではなくキーの番号なので、結果がPCの日本語入力の設定に左右されます。

## 3. 参考にしたもの

| 参考元 | 参考にしたこと | 変えたこと |
| --- | --- | --- |
| [examples/device/hid_boot_interface/src/usb_descriptors.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/device/hid_boot_interface/src/usb_descriptors.c) | キーボードの記述子、10msの間隔 | マウスとリモートウェイクアップを除いた |
| [examples/device/hid_boot_interface/src/main.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/device/hid_boot_interface/src/main.c) | `tud_hid_`関数とコールバックの使い方 | 例は、押している間は10msごとに送り続ける。変化したときだけ送る形にした |
| [src/class/hid/hid.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/class/hid/hid.h) | キーの名前 (`HID_KEY_A`など) | - |
| [src/class/hid/hid_device.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/class/hid/hid_device.c) | `tud_hid_ready()`がfalseになる条件、送信完了の通知 | - |
| [src/device/usbd.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/device/usbd.c)、[src/portable/renesas/rusb2/dcd_rusb2.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/portable/renesas/rusb2/dcd_rusb2.c) | 切り離しとつなぎ直しの動き | 足りない通知を補った |
| `template`の`src/app.c` | チャタリングを除く`switch_task` | 送れるまで試す形にした |

`usb_watch`の自動再接続は、参考元の例にはなく、このサンプルのために作ったものです。

## 4. ハードウェアマニュアルとの照合

相手は[Rev.2.40の日本語版](README.md#ハードウェアマニュアルとの照合)です。クロック、端子、割り込みは[cdc_echo.md の4章](cdc_echo.md#4-ハードウェアマニュアルとの照合)と同じです。ここでは、自動再接続だけを説明します。

| 処理 | マニュアルの説明 | 場所 |
| --- | --- | --- |
| `usb_port_detach`: `tud_disconnect()`が`DPRPU`を0にする | D+のプルアップがなくなり、PCに「切断された」と見せることができる | 36.2.1 (p.1525)、36.3.1.3 (p.1586) |
| `usb_port_attach`: 5Vがあるときだけ`DPRPU`を1にする | PCへの接続を認識した後で、`DPRPU`を1にする | 36.3.1.3 (p.1586) |

どちらも一致しました。「ケーブルの抜き差しと同じ効果」という考え方は、マニュアルからも裏付けられます。切り離しておく時間 (0.5秒) の決まりは、36章には見つかりませんでした。
