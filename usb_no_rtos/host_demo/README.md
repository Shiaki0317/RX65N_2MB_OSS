# USBホスト (TinyUSB、RTOSなし)

RSK+ RX65N-2MBを、PCの代わりに**機器をつながれる側 (ホスト)** にします。USB0_1に挿したキーボードの文字と、USBメモリのファイル一覧を、G1CUSB0のシリアルに表示します。[usb/host_demo](../../usb/host_demo/README.md)を、RTOSを使わずに作り直したものです。

2026-12-30に、キーボードとUSBメモリをUSBハブでつなぎ、実機の`make test-hw`に合格しました ([実施内容](../doc/03_実施内容.md))。

## 準備: ジャンパを変える

> **必ず基板の電源を切り、USB0_2のケーブルを抜いてから変えてください。** ホスト用の設定では、基板がUSBのコネクタに5Vを出します。USB0_2がPCにつながったままだと、両方の5Vがぶつかり、PCや基板が壊れる恐れがあります。

1. 基板の電源を切る
2. **USB0_2のケーブルを抜く**。ホストとして使う間は挿さない
3. ジャンパを変える

   | ジャンパ | ホスト用 (この`host_demo`) | デバイス用 (他のサンプル、出荷時) |
   | --- | --- | --- |
   | J7 | **1-2** | 2-3 |
   | J16 | **2-3** | 1-2 |

4. USB0_1 (大きい四角のコネクタ) に、キーボードかUSBメモリを挿す
5. 基板の電源を入れる

他のサンプルに戻すときは、電源を切り、USB0_1の機器を外してから、ジャンパを元に戻します。

## 動作とコマンド

表示、LED、スイッチ、使える機器、USBハブの注意、`make test-hw`の注意は、[usb/host_demo](../../usb/host_demo/README.md#動作)と同じです。

## 処理の流れ

```text
app_loop (何度でも呼ばれる)
 ├ background_poll
 │  ├ tuh_task    機器の認識、キーボードの文字、読み出しの完了
 │  ├ power_poll  5msごとに、5V、過電流、SW1、バスの停止を見る
 │  ├ blink_poll  500msごとにLED0を切り替える
 │  └ log_poll    記録を1文字ずつ送る
 └ storage_poll   USBメモリがつながっていれば、一覧を作る
                  読み出しを待つ間は、background_pollを呼び続ける
```

`storage_poll`を、`background_poll`や`_cb`関数から呼ばないでください。待っている処理の中で、もう1つの一覧が始まってしまいます。理由は[解説書の6章](../doc/01_解説書.md#6-長く待つ処理-host_demoの一覧)にあります。

## usb/host_demoから変えた所

`cdc_echo`と共通の変更は、[cdc_echoのREADME](../cdc_echo/README.md#usbcdc_echoから変えた所)にあります。

| ファイル | 内容 |
| --- | --- |
| `src/app.c` | `power_task`を`power_poll`に変更。`storage_task`、`usbh_defer_func`、通知を、`storage_poll`と`background_poll`に変更 |
| `src/usb_port.c` | バスを直すときの排他を`board_irq_disable`に変更 |
| `include/app_config.h` | `LOG_BUFFER_BYTES`は2048。長い一覧のため |
| `src/fat.c`、`include/fat.h` | 同じ |
