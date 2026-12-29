# cdc_led の実装解説

PCから`1`を送るとLED2が点灯し、`0`を送ると消灯します。[cdc_echo](cdc_echo.md)の、受け取った文字の処理だけを変えました。使い方は[README](../../cdc_led/README.md)にあります。

## 1. cdc_echoからの差分

| ファイル | 行数 | 変更 |
| --- | --- | --- |
| `src/app.c` | +29 / -9 | `echo`を、命令を実行する`run_command`と`handle_commands`に置き換える |
| `include/app_config.h` | +2 / -1 | 操作するLED (`CONTROL_LED`) を加え、起動時の文を変える |
| `Makefile` | +1 / -1 | 出力するファイルの名前 |
| `scripts/hw.py`、`scripts/usbhost.py` | +39 / -26、+3 / -3 | 返事の内容とLED2の状態を調べる |
| `tests/sim.expected` | +1 / -1 | 起動時の文 |

`usb_port.c`、`usb_descriptors.c`、`tusb_config.h`は同じです。

## 2. 変更の内容と理由

### 2-1. 命令を実行する

```c
static const char *run_command(char c)
{
    switch (c) {
    case '1':
        board_led_on(CONTROL_LED);
        return "LED2 on\r\n";
    /* 省略 */
    case '\r':
    case '\n':
        return NULL;            /* echoコマンドなどが付ける改行は無視する */
    default:
        return "? (0 or 1)\r\n";
    }
}
```

- **なぜ1文字の命令か:** 行の終わりを待ったり、途中の文字をためたりせずに済み、最初の例として分かりやすいためです (推定)。
- **なぜ返事を返すか:** 命令が届いたことをPC側で確かめられ、自動検証にも使えるためです (推定)。
- **なぜ改行を無視するか:** `echo 1`のように送ると、改行も届きます。無視しないと「? (0 or 1)」という余計な返事が出ます。

### 2-2. 返事を失わない

```c
    while (tud_cdc_available() && tud_cdc_write_available() >= REPLY_MAX) {
        const char *reply = run_command((char)tud_cdc_read_char());
```

`cdc_echo`では、受け取る量と返す量が同じでした。ここでは1文字の命令に最大12文字の返事をするので、「届いた分だけの空き」では足りません。返事1つ分の空き (`REPLY_MAX`=16) があるときだけ、次の命令を読みます。

### 2-3. USBの設定を変えない

PCから見れば、どちらも同じ仮想シリアルポートです。「USBの部分はそのままで、自分の機能だけを変えられる」ことを示すため、記述子にも手を入れていません。そのため、PCに見える名前は`RX65N CDC Echo`のままです。

## 3. 参考にしたもの

| 参考元 | 参考にしたこと |
| --- | --- |
| [cdc_echo](cdc_echo.md) の`src/app.c` | 空きを確かめてから読み、受信時と送信完了時の両方から呼ぶ形 |
| `template`の`src/board.c` | `board_led_on`、`board_led_off` |

命令と返事は、このサンプルのために決めたものです。新しく参考にした外部の資料は、作業の記録にありません。

## 4. ハードウェアマニュアルとの照合

USBの設定は`cdc_echo`と同じコードなので、[cdc_echo.md の4章](cdc_echo.md#4-ハードウェアマニュアルとの照合)がそのまま当てはまります。このサンプルで加えた処理は、USBのレジスタを直接操作しません。
