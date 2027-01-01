/* アプリの設定。まずここの値を変えて、動作の変化を確かめる */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* PCから見える名前と番号。番号は他のサンプルと別にする */
#define USB_PRODUCT_NAME    "RX65N Self Keyboard RTOS"
#define USB_PRODUCT_ID      0x4015

/* LEDの点滅 */
#define BLINK_LEDS          LED0        /* 点滅: プログラムが動いている */
#define USB_LED             LED1        /* 点灯: PCに認識されている */
#define BLINK_INTERVAL_MS   500         /* 点灯と消灯を切り替える間隔 */

/* キーボード。キーの番号は、USBの規格 (HID Usage Tables) で決まっている */
#define KEY_SW1             USB_KEY_A           /* SW1: a */
#define KEY_SW2             USB_KEY_BACKSPACE   /* SW2: 1文字消す */
#define KEY_SW3             USB_KEY_ENTER       /* SW3: 改行 */

/* 自動再接続 (どちらもSWITCH_POLL_MSの倍数にする) */
#define RECONNECT_TIMEOUT_MS 2000       /* キーを送れない状態がこの時間続いたら、つなぎ直す */
#define RECONNECT_OFF_MS    500         /* 切り離しておく時間。短すぎるとPCが気付かない */

/* スイッチ */
#define SWITCH_POLL_MS      5           /* 読み取る間隔 */
#define SWITCH_DEBOUNCE_MS  20          /* この時間続けて同じ状態なら、押した／離したと判断する */

/* 動作記録用のシリアル (USBシリアル G1CUSB0)。今回作るUSB (USB0_2) とは別のもの */
#define UART_BAUD           115200UL    /* PC側も同じ値にする */
#define STARTUP_MESSAGE     "RX65N self-made USB keyboard (RTOS)\r\n"

/* タスクの優先度 (1〜4、大きいほど優先) */
#define USB_PRIORITY        3
#define SWITCH_PRIORITY     2
#define BLINK_PRIORITY      2
#define LOG_PRIORITY        1

#endif
