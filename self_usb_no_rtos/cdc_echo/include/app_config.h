/* アプリの設定。まずここの値を変えて、動作の変化を確かめる */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* PCから見える名前と番号。番号は他のサンプルと別にする */
#define USB_PRODUCT_NAME    "RX65N Self USB"
#define USB_PRODUCT_ID      0x4010

/* LEDの点滅 */
#define BLINK_LEDS          LED0        /* 点滅: プログラムが動いている */
#define USB_LED             LED1        /* 点灯: PCに認識されている */
#define SUSPEND_LED         LED2        /* 点灯: PCが休止させている */
#define BLINK_INTERVAL_MS   500         /* 点灯と消灯を切り替える間隔 */

/* PCを休止から起こすスイッチ */
#define WAKEUP_SW           SW1_MASK
#define WAKEUP_POLL_MS      20          /* スイッチを見る間隔。接点の細かな揺れより長くする */

/* 動作記録用のシリアル (USBシリアル G1CUSB0)。今回作るUSB (USB0_2) とは別のもの */
#define UART_BAUD           115200UL    /* PC側も同じ値にする */
#define LOG_BUFFER_BYTES    256         /* まだ送っていない文字をためる量 */
#define STARTUP_MESSAGE     "RX65N self-made USB (no RTOS)\r\n"

#endif
