/* アプリの設定。まずここの値を変えて、動作の変化を確かめる */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* LEDの点滅 */
#define BLINK_LEDS          LED0        /* 点滅: プログラムが動いている */
#define USB_LED             LED1        /* 点灯: PCに認識されている */
#define CONTROL_LED         LED2        /* PCからの文字で操作する */
#define BLINK_INTERVAL_MS   500         /* 点灯と消灯を切り替える間隔 */

/* 動作記録用のシリアル (USBシリアル G1CUSB0)。今回作るUSB (USB0_2) とは別のもの */
#define UART_BAUD           115200UL    /* PC側も同じ値にする */
#define STARTUP_MESSAGE     "RX65N USB LED control\r\n"

/* タスクの優先度 (1〜4、大きいほど優先) */
#define USB_PRIORITY        3
#define BLINK_PRIORITY      2
#define LOG_PRIORITY        1

#endif
