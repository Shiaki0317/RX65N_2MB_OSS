/* アプリの設定。まずここの値を変えて、動作の変化を確かめる */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* LED */
#define BLINK_LEDS          LED0        /* 点滅: プログラムが動いている */
#define USB_LED             LED1        /* 点灯: キーボードかUSBメモリを使える */
#define ACCESS_LED          LED2        /* 点灯: USBメモリを読んでいる */
#define ERROR_LED           LED3        /* 点灯: 過電流かジャンパの誤りで、USB0_1の5Vを止めた */
#define BLINK_INTERVAL_MS   500         /* 点灯と消灯を切り替える間隔 */

/* USB0_1に出す5V */
#define POWER_SW            SW1_MASK    /* 押すと5Vを入れ直す */
#define POWER_OFF_MS        1000        /* 入れ直すときに止めておく時間 */
#define OVERCURRENT_MS      20          /* 過電流がこの時間続いたら止める。挿した瞬間の大きな電流は数えない */

/* スイッチ */
#define SWITCH_POLL_MS      5           /* 読み取る間隔 */
#define SWITCH_DEBOUNCE_MS  20          /* この時間続けて同じ状態なら、押した／離したと判断する */

/* USB */
#define USB_POLL_MS         5           /* 何も起きなくても、時間切れなどを調べる間隔 */

/* USBメモリ */
#define LIST_MAX            50          /* 表示するファイルの最大の数 */

/* 結果を表示するシリアル (USBシリアル G1CUSB0) */
#define UART_BAUD           115200UL    /* PC側も同じ値にする */
#define STARTUP_MESSAGE     "RX65N self-made USB host (RTOS)\r\n"

/* タスクの優先度 (1〜4、大きいほど優先) */
#define USB_PRIORITY        4
#define POWER_PRIORITY      3
#define STORAGE_PRIORITY    2
#define BLINK_PRIORITY      2
#define LOG_PRIORITY        1

#endif
