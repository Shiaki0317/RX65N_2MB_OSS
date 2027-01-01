/* アプリの設定。まずここの値を変えて、動作の変化を確かめる */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* PCから見える名前と番号。番号は他のサンプルと別にする */
#define USB_PRODUCT_NAME    "RX65N Self Disk RTOS"
#define USB_PRODUCT_ID      0x4017

/* LEDの点滅 */
#define BLINK_LEDS          LED0        /* 点滅: プログラムが動いている */
#define USB_LED             LED1        /* 点灯: PCがディスクを使える。取り出すか、抜くと消灯 */
#define ACCESS_LED          LED2        /* 点灯: PCが読み書きしている */
#define ACCESS_LED_MS       100         /* 読み書きが終わってから消すまでの時間 */
#define BLINK_INTERVAL_MS   500         /* 点灯と消灯を切り替える間隔 */

/* スイッチ */
#define LOAD_SW             SW1_MASK    /* PCで取り出したディスクを入れ直す */
#define SWITCH_POLL_MS      5           /* 読み取る間隔。LEDと記録も、この間隔で更新する */
#define SWITCH_DEBOUNCE_MS  20          /* この時間続けて同じ状態なら、押した／離したと判断する */

/* 動作記録用のシリアル (USBシリアル G1CUSB0)。今回作るUSB (USB0_2) とは別のもの */
#define UART_BAUD           115200UL    /* PC側も同じ値にする */
#define STARTUP_MESSAGE     "RX65N self-made USB RAM disk (RTOS)\r\n"

/* タスクの優先度 (1〜4、大きいほど優先) */
#define DISK_PRIORITY       3
#define BLINK_PRIORITY      2
#define LOG_PRIORITY        1

#endif
