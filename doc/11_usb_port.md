# usb_port.c

[目次](README.md)

`src/usb_port.c`は、**RX65NのUSB回路 (USB0) と、USBの処理を行うTinyUSBをつなぐ**ファイルです。クロック、端子、割り込みを設定し、TinyUSBに足りない処理を補います。

USBのサンプル10個 (`usb`の5つと`usb_no_rtos`の5つ) にあります。使い方は`include/usb_port.h`にまとまっています。

## 1. 受け持つ範囲

```text
app.c              届いた文字やキーをどう扱うか
  │
TinyUSB            USBの決まりに沿ったやり取り。USB回路のレジスタも操作する
  │
usb_port.c         USB回路を使えるようにする。割り込みをTinyUSBへ渡す
  │
USB0 (RX65N) ── 端子、ジャンパ ── USBコネクタ
```

TinyUSBは多くのマイコンで使えるように作られているので、クロックや端子など、マイコンと基板で決まる設定は自分で用意します。それが`usb_port.c`です。

**TinyUSB本体は変更しません。** 足りない処理は、すべて`usb_port.c`で補っています。

## 2. プロジェクトごとの違い

`usb_port.c`は6種類あります。役割の違い3つと、FreeRTOSの有無の組み合わせです。

| 種類 | プロジェクト | USBでの役割 | 加わる処理 |
| --- | --- | --- | --- |
| 基本 | `cdc_echo`、`cdc_led`、`msc_ramdisk` | デバイス (PCにつながれる側) | - |
| キーボード | `hid_keyboard` | デバイス | 切り離しと、つなぎ直し |
| ホスト | `host_demo` | ホスト (機器をつなぐ側) | 5Vの管理、止まったバスの発見 |

FreeRTOSの有無で、次の点が違います。

| | FreeRTOSを使う版 | 使わない版 |
| --- | --- | --- |
| 割り込みの優先レベル | 4 (`configMAX_SYSCALL_INTERRUPT_PRIORITY`) | 4 (数字で書く) |
| レベルの理由 | 割り込みの中でFreeRTOSのキューを使う。4を超えると異常停止する | 1msの時計 (5) を先に受け付ける |
| 割り込みを止める方法 | `taskENTER_CRITICAL` | `board_irq_disable` |
| TinyUSBに時刻を教える関数 | なし | `tusb_time_millis_api` |

## 3. usb_port_init

`board_init`の後、`tusb_init`の前に1回だけ呼びます。

| 順番 | 設定 | 内容 |
| --- | --- | --- |
| 1 | `SCKCR2 = 0x0041` | PLLの240MHzを5で割り、USBに必要な48MHzを作る |
| 2 | `MSTP(USB0) = 0` | USB回路にクロックを送る。これより前は、USBのレジスタを操作できない |
| 3 | P16の設定 | 役割によって違う (下の表) |
| 4 | `SLIBR185 = 62` | USBの割り込み (要因番号62) を、185番に割り当てる |
| 5 | `IR = 0`、`IPR = 4` | 残っている要求を消し、優先レベルを決める |

1と2は保護されているので、`PRCR`で保護を外してから書き、終わったら戻します。

割り込みの許可 (`IEN`) は、ここでは行いません。準備ができてから、TinyUSBが行います。TinyUSBは185番を許可する作りなので、**4の番号と[vectors.c](07_vectors.md#34-割り込みの表)の番号は、185から変えられません。**

### P16の役割

同じ端子が、デバイスとホストで逆の向きになります。基板のジャンパも変えます。

| | デバイス | ホスト (`host_demo`) |
| --- | --- | --- |
| P16の向き | 入力 | 出力 |
| P16の意味 | PCから5Vが来たことを知る | Highにすると、つないだ機器に5Vを出す |
| 設定 | `P16PFS = 0x11`、`PMR = 1` (USB回路につなぐ) | 普通のポートのまま、Lowにしてから出力にする |
| P14 | 使わない | 入力。Lowなら電流が多すぎる |
| ジャンパ | J7=2-3、J16=1-2 (出荷時) | J7=1-2、J16=2-3 |
| つなぐコネクタ | USB0_2 (PCへ) | USB0_1 (機器を挿す) |

**`host_demo`の`usb_port_init`は、最初にP16を読みます。** Highなら、ジャンパがデバイス用のままでPCから5Vが来ていると判断し、何も設定せずに`false`を返します。5Vどうしがぶつかるのを防ぐためです。

ただし、**J7の位置と、USB0_2のケーブルはプログラムでは分かりません。** ジャンパを変えるときは、電源を切り、[host_demoの手順](../usb/host_demo/README.md)のとおりに目で確かめてください。

## 4. 割り込み

USBで何かが起きると、`usb0_usbi0_isr`が動きます。

```c
void __attribute__((interrupt)) usb0_usbi0_isr(void)
{
    tud_int_handler(0);         /* host_demoではtuh_int_handler(0)だけ */
    if (USB0.INTSTS0.BIT.VBSTS == 0 && tud_connected()) {
        dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, true);
    }
}
```

`tud_int_handler`は、起きたことを記録するだけです。`app.c`の`_cb`関数は、後で`tud_task`の中から呼ばれます。

後半の`if`は、切断を補う処理です。TinyUSBのRX用の処理は、ケーブルが抜けて5Vが消えても、`app.c`へ知らせません。そこで5Vを自分で調べ、「抜かれた」と伝えます。これがないと`tud_umount_cb`が呼ばれず、LED1が点いたままになります。

## 5. 使える関数

| 関数 | 種類 | 働き |
| --- | --- | --- |
| `usb_port_init()` | 全部 | USB回路を使えるようにする。ホストだけ、成否を返す |
| `usb_port_powered()` | キーボード | PCから5Vが来ているか |
| `usb_port_detach()` | キーボード | PCから見えなくする。ケーブルを抜いたのと同じ効果 |
| `usb_port_attach()` | キーボード | また見えるようにする |
| `usb_port_vbus(on)` | ホスト | USB0_1への5Vを出す、止める |
| `usb_port_overcurrent()` | ホスト | 電流が多すぎるか |
| `usb_port_poll()` | ホスト | 下の3つを確かめる。5msごとに呼ぶ |

### 5.1 切り離しと、つなぎ直し (キーボード)

PCがキーの情報を受け取りに来ない状態が続いたとき、`app.c`が`usb_port_detach`と`usb_port_attach`を呼んで、つなぎ直します。

操作の間は割り込みを止めます。同じレジスタを、割り込みの中のTinyUSBも書き換えるためです。

使わない版の`board_irq_enable`は、呼ぶ前の状態に関係なく、割り込みを許可します。**割り込みを禁止している所から、`usb_port_detach`や`usb_port_attach`を呼ばないでください。** 戻ったときに、許可された状態になります。

### 5.2 usb_port_poll (ホスト)

TinyUSBが行わない3つの処理を補います。

| 確かめること | 行うこと | ないと起きること |
| --- | --- | --- |
| 低速な機器か、ハブがつながっている | `TRNENSEL`を1にする | 通信の異常で、バス全体が止まることがある |
| 機器がないのに、リセットを出し続けている | リセットを終える | 次に挿した機器を見つけられない |
| 機器があるのに、バスが止まっている | 抜けたことにして、`true`を返す | 打鍵も抜き差しも反応しなくなる |

`true`が返ったら、`app.c`が5Vを切り、1秒後に入れ直して、最初から認識し直します。

どれも、実機の試験で見つかった問題への対処です。経緯は[host_demoの実装解説](../usb/doc/05_実装解説/host_demo.md#2-3-tinyusbに足りない処理を補う-usb_portcのusb_port_poll)にあります。

### 5.3 tusb_time_millis_api (FreeRTOSを使わない版)

TinyUSBが時間を測るために呼ぶ関数です。`board_millis`の値を返すだけです。FreeRTOSを使う版では、TinyUSBがFreeRTOSの時刻を使うので要りません。

実際に使われるのは`host_demo`だけです。デバイスの4つでは呼ばれないので、リンカが取り除きます。

## 6. 変更するとき

| したいこと | 注意 |
| --- | --- |
| 別のUSBデバイスを作る | `usb_port.c`は、基本の種類をそのまま写す。変えるのは`app.c`、[usb_descriptors.c](12_usb_descriptors.md)、`tusb_config.h` |
| PLLの速さを変える | `SCKCR2`で48MHzになるか。選べるのは2、3、4、5で割った値だけ |
| 優先レベルを変える | FreeRTOSを使う版は4まで。使わない版は、1msの時計 (5) より低くする |
| 割り込みの番号を変える | できない (TinyUSBが185番を使う) |
| TinyUSBの版を上げる | 4章と5.2の補う処理が、まだ要るか、二重にならないかを確かめる。更新の方法は[環境構築手順の7章](../demo/doc/01_環境構築手順.md#7-freertosとtinyusbの版) |

`cdc_echo`、`cdc_led`、`msc_ramdisk`の`usb_port.c`は同じ内容です。1つを直したら、残りにも写します。

## 7. うまく動かないとき

| 症状 | 疑う所 |
| --- | --- |
| PCが何も反応しない (デバイス) | ジャンパがデバイス用か。ケーブルがUSB0_2に入っているか。`usb_port_init`を呼んだか |
| 最初の割り込みで止まる | [vectors.c](07_vectors.md#7-default_handlerで止まったとき)の185番に登録したか |
| ケーブルを抜いてもLED1が消えない | 4章の`if`があるか |
| `POWER: J16 is not in the host position`と出る (ホスト) | 電源を切り、ジャンパとUSB0_2のケーブルを見る |
| `POWER: overcurrent`と出る (ホスト) | 機器を抜き、SW1を押す |
| `undefined reference to 'tusb_time_millis_api'` | 使わない版の`host_demo`で、5.3の関数を消していないか |

PCがデバイスを見つけたかは、Linuxなら`lsusb`で確かめられます。

## 8. 参考にした資料

[RX65N Group, RX651 Group User's Manual: Hardware](https://www.renesas.com/en/document/mah/rx65n-group-rx651-group-users-manual-hardware) Rev.2.40 (R01UH0590EJ0240、英語版)

| 章 | ページ | 内容 |
| --- | --- | --- |
| 9.2.3 | 306 | USBのクロック (`SCKCR2`) |
| 15.2.26、表15.3 | 451、453 | 割り込みの割り当て、USB0の要因番号 |
| 23.2.3 | 852 | P16の機能の選択 |
| 36.2.3 | 1498 | リセットとバスの動作 (`USBRST`、`UACT`) |
| 36.2.12 | 1514 | 低速な機器の設定 (`TRNENSEL`) |
| 36.2.13、36.2.14 | 1515〜1520 | 5Vの状態 (`VBSTS`)、接続と通信の異常 |
| 36.4.1 | 1600 | USB回路へのクロック |

そのほかの資料は次のとおりです。

- マニュアルと1つずつ照合した結果: [cdc_echo](../usb/doc/05_実装解説/cdc_echo.md#4-ハードウェアマニュアルとの照合)、[host_demo](../usb/doc/05_実装解説/host_demo.md#5-ハードウェアマニュアルとの照合)。手順どおりでない点も書いてあります
- その値を選んだ理由: [ハードウェア設定の解説の6章](../template/doc/ハードウェア設定の解説.md#6-usb0-usbのサンプルだけ)
- TinyUSBの[rusb2_rx.h](../usb/third_party/tinyusb/src/portable/renesas/rusb2/rusb2_rx.h) (185番を使うこと)、[tusb.c](../usb/third_party/tinyusb/src/tusb.c) (時刻の関数)
- 基板の回路図 R20UT3887EG0200 Rev.2.00

### 確認方法

| 内容 | 方法 |
| --- | --- |
| 2章の違い | 10個の`usb_port.c`を比べた |
| 3章の値 | `usb_no_rtos`の`cdc_echo`、`hid_keyboard`、`host_demo`をシミュレータで動かし、`usb_port_init`の後のレジスタを読んだ。P16がHighなら`host_demo`が何も設定しないことも確かめた |
| 5.3 | `usb_no_rtos`の`cdc_echo`と`host_demo`の複製で、関数を消してビルドした。エラーになったのは`host_demo`だけ |
| USBの通信 | 10個とも、以前に基板の`make test-hw`で合格している。この資料のために、改めて動かしてはいない |
| 7章 | 仕組みからの推定と、開発中に起きた問題の記録による |
