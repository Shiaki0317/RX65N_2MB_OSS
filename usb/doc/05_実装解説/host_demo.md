# host_demo の実装解説

基板がPCの役割 (ホスト) になり、キーボードの文字とUSBメモリのファイル一覧をシリアルに表示します。[cdc_echo](cdc_echo.md)から作りましたが、変更は5つの中で最も大きくなりました。使い方とジャンパの変更は[README](../../host_demo/README.md)にあります。

## 1. cdc_echoからの差分

| ファイル | 行数 | 変更 |
| --- | --- | --- |
| `src/app.c` | +387 / -41 | 5Vの管理、機器の認識、キーの表示、ファイル一覧 |
| `src/fat.c`、`include/fat.h` | 新規 238、22 | FAT12/16/32のルートを読む |
| `src/usb_port.c`、`include/usb_port.h` | +60 / -14、+8 / -1 | 5Vの出力、過電流、低速な機器の設定、止まったバスの検出 |
| `src/usb_descriptors.c` | 削除 77 | 自己紹介するのは相手の機器なので不要 |
| `include/tusb_config.h` | +9 / -6 | デバイス機能をホスト機能に変える |
| `include/app_config.h` | +22 / -5 | LED2とLED3、5V、スイッチ、一覧の設定 |
| `include/app.h` | +1 / -1 | `app_log`の説明。変わる文も渡せるようにした |
| `Makefile` | +3 / -3 | ホスト用のソースに変える |
| `scripts/hw.py`、`scripts/usbhost.py` | +127 / -85、+2 / -21 | 5Vの入れ直し、過電流、バスの停止を調べる |
| `tests/` | +4 / -1 | 端子の初期値と、起動時の文 |

## 2. 変更の内容と理由

### 2-1. ホスト機能に変える (Makefile、tusb_config.h)

加えたソースは`host/usbh.c`、`host/hub.c`、`class/hid/hid_host.c`、`class/msc/msc_host.c`、`hcd_rusb2.c`です。設定の値の多くは、試験で問題が見つかって決まりました。

| 設定 | 値 | 理由 |
| --- | --- | --- |
| `CFG_TUH_HUB` | 1 | 無効だと、ハブをつないだときに何も表示されなかった |
| `CFG_TUH_DEVICE_MAX` | 2 | ハブでキーボードとUSBメモリを同時に使うため |
| `CFG_TUH_ENUMERATION_BUFSIZE` | 1024 | Webカメラの設定情報が561バイトあり、512では認識をやめてしまった |
| `CFG_TUH_CONTROL_TIMEOUT_MS` | 1000 | 応答しない機器を待つ間は次の機器を認識できない。5秒は長すぎた |
| `CFG_TUH_HID` | 4 | 1台で複数のインターフェースを持つキーボードがある |

### 2-2. 5Vを自分で管理する (usb_port.c、app.c)

```c
    /* J16が1-2 (デバイス用) でUSB0_2がPCにつながっていると、P16はHighになる。2-3なら基板の抵抗でLow */
    if (PORT1.PIDR.BIT.B6 != 0) {
        return false;
    }
```

- **なぜ起動時に調べるか:** ジャンパがデバイス用のまま5Vを出すと、PCの5Vとぶつかるおそれがあるためです。J7の位置とUSB0_2のケーブルは分からないので、人が確かめます。
- **なぜP16を普通のポートとして使うか:** 過電流のときに、プログラムの判断で5Vを止めるためです。
- **なぜ20ms待って過電流と判断するか:** 機器を挿した瞬間は、正常でも大きな電流が流れるためです。
- **なぜ`tusb_init`の後に5Vを出すか:** 機器を受け入れる準備を先に済ませるためです。

### 2-3. TinyUSBに足りない処理を補う (usb_port.cのusb_port_poll)

5msごとに、3つのことを確かめます。TinyUSBは変更しない方針なので、外側で補っています。

#### (1) 低速な機器のための設定

```c
    USB0.SOFCFG.BIT.TRNENSEL = (hcd_port_speed_get(0) == TUSB_SPEED_LOW || tuh_connected(HUB_ADDR)) ? 1 : 0;
```

最初は、低速なキーボードを直接つないだときだけ有効にしていました。ところが、ハブの先につなぐと、認識の途中でUSBの通信全体が止まることがありました。ハブの先に低速な機器があるときにも必要だったため、ハブをつないでいる間も有効にしています。問題の読み出しを繰り返す試験 (各4回) では、無効だと6〜12回で失敗し始め、有効にすると約800回成功しました。

#### (2) 出たままのリセットを終える

```c
    if (USB0.INTENB1.BIT.ATTCHE != 0 && USB0.DVSTCTR0.BIT.USBRST != 0) {
        hcd_port_reset_end(0);
    }
```

リセットの途中で機器が抜けると、TinyUSBはリセットを出したままにします。次の接続を検出できず、SW1でも戻らなかったため加えました。

#### (3) 止まったバスを見つける

```c
    if (USB0.INTENB1.BIT.ATTCHE != 0 || USB0.DVSTCTR0.BIT.UACT != 0) {
        return false;
    }
```

通信の異常 (`EOFERR`) が起きると、USB回路はバスを止めます (`UACT`=0)。TinyUSBはこれを見ていないため、止まったままになります。見つけたら、機器が抜けたことにして`true`を返し、`power_task`が5Vを入れ直します。最初は「つなぎ直すだけ」にしましたが、機器の状態が元に戻らず認識できなかったため、5Vから始める形にしました。

### 2-4. 機器の認識を表示する (app.c)

使える機器は、`s_ready_devices`にアドレスごとのビットで覚えます。1つの変数で「あり / なし」だけを覚えると、2台のうち1台を抜いただけでLED1が消えてしまうためです。対応しない機器にも`USB: not a keyboard or a USB memory`と表示し、壊れているのか対象外なのかを区別できるようにしました。

### 2-5. キーを文字にする (app.c)

- **前回の状態と比べる:** キーボードは「今押しているキー」を送るので、押し続けると同じキーが何度も届きます。新しく増えたキーだけを表示します。
- **機器ごとに覚える:** 2台のキーボードをつないだときに、互いの状態が混ざらないようにするためです。同じ種類の2台での動作は、まだ試していません。
- **`0x01`は無視する:** 同時に押しすぎて判別できないことを表すコードです。

### 2-6. ファイル一覧を別のタスクで作る (app.c)

```c
/* TinyUSBの読み出しは、usb_taskの中から頼む決まりになっている */
static void read_start(void *arg)
```

- **なぜ別のタスクか:** 一覧を作る間は、読み出しの完了を何度も待ちます。`usb_task`の中で待つと、完了の知らせも処理できません。`storage_task`が待ち、読み出しの依頼だけを`usbh_defer_func`で`usb_task`に渡します。
- **なぜ番号 (`s_read_id`) を付けるか:** 時間切れの後に遅れて届いた結果を、次の読み出しの結果と間違えないためです。
- **なぜ記録のキューを半分空けるか:** 一覧は長いので、キューを埋めると、その間に打った文字が捨てられます。
- **なぜ記録をコピーで渡すか:** `cdc_echo`は固定の文だけなので、場所を渡せば十分でした。ここではファイル名など毎回変わる文を送るため、中身ごと渡します。

### 2-7. FATを読む (fat.c)

- **読むだけにする:** つないだUSBメモリの中身を壊さないためです。
- **ハードウェアから切り離す:** 読み出しの関数を引数で受け取るので、PC上でも試せます。3種類のFATと、壊れたデータでも確かめました。
- **必ず終わるようにする:** 壊れて輪になったFAT32でも止まるよう、たどる回数をクラスタの数までに限ります。
- **長い名前に対応する:** 日本語のファイル名は長い名前の形で記録されます。UTF-8に変えて表示します。

FatFsなどの既製品を使わず自作した理由は、記録に残っていません。ルートの一覧を読むだけなら、小さなコードで足ります。

## 3. 試験を通じて変えた順番

| 版 | 変更 | きっかけ |
| --- | --- | --- |
| 1 | 最初の版 (直結だけ) | - |
| 2 | ハブに対応 | ハブをつなぐと何も表示されない |
| 3 | 設定情報を受け取る場所を1024バイトにする | Webカメラで`USB: found`の後に何も出ない |
| 4 | 2台同時、待ち時間を1秒にする | 同時に使いたい。認識がまれに約5秒止まる |
| 5 | ハブ使用時の`TRNENSEL`、止まったバスからの復帰 | 打鍵も抜き差しも表示されなくなった |
| 6 | 出たままのリセットを終える | キーボード直結で、復帰の処理が働かない |

詳しい原因は[実施内容の7章](../03_実施内容.md#7-途中で起きた問題)、試験の結果は[04_試験結果.md](../04_試験結果.md)にあります。

## 4. 参考にしたもの

| 参考元 | 参考にしたこと | 変えたこと |
| --- | --- | --- |
| [examples/host/cdc_msc_hid_freertos/src/tusb_config.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/host/cdc_msc_hid_freertos/src/tusb_config.h) | ホスト用の設定の項目 | 使わないCDCを除き、台数とバッファを変えた |
| [examples/host/cdc_msc_hid_freertos/src/hid_app.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/host/cdc_msc_hid_freertos/src/hid_app.c) | 前回と比べて新しいキーだけを表示する方法、`HID_KEYCODE_TO_ASCII` | 機器ごとに覚える。`0x01`を無視する。マウスは使わない |
| [examples/host/cdc_msc_hid_freertos/src/msc_app.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/host/cdc_msc_hid_freertos/src/msc_app.c) | USBメモリの認識と容量の取得 | 製品名の表示をなくし、ファイル一覧を加えた |
| [examples/host/msc_file_explorer/src/msc_app.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/examples/host/msc_file_explorer/src/msc_app.c) | `tuh_msc_read10`でブロックを読む方法 | 完了を別のタスクで待つ形にした。FATの処理は自作 |
| [src/host/usbh.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/host/usbh.c)、[src/host/hub.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/host/hub.c) | 認識の流れ、ハブに割り当てるアドレス、時間切れ | - |
| [src/host/usbh_pvt.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/host/usbh_pvt.h) | `usbh_defer_func` (TinyUSBの内部用の関数) | - |
| [src/portable/renesas/rusb2/hcd_rusb2.c](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/portable/renesas/rusb2/hcd_rusb2.c)、[src/portable/renesas/rusb2/rusb2_type.h](https://github.com/hathach/tinyusb/blob/2d09fd9ba9179ce2ed3853a685d65bfbd35165a6/src/portable/renesas/rusb2/rusb2_type.h) | 接続と切断の処理、レジスタの意味 | 足りない処理を`usb_port_poll`で補った |
| 回路図 (4、7、18ページ) | P16が電源スイッチIC (MIC2025-1) のEN、P14が過電流の知らせであること | - |
| SH7264のマニュアル ([p.1400](https://cellphone.manualsonline.com/manuals/mfg/renesas/sh7264.html?p=1400)、[p.1439](https://cellphone.manualsonline.com/manuals/mfg/renesas/sh7264.html?p=1439)) | `EOFERR`でバスが止まること | - |

> - SH7264はRX65Nとは別のマイコンです。似たUSB回路の資料として参考にしました。RX65Nのマニュアルとは照合していませんが、実機でも`EOFERR`=1、`UACT`=0になることを確かめました。
> - `usbh_defer_func`は内部用の関数なので、TinyUSBの版を上げると変わる可能性があります。
