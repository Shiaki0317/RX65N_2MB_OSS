/* アプリの設定。まずここの値を変えて、動作の変化を確かめる */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* LEDの点滅 */
#define BLINK_LEDS          LED0        /* 点滅させるLED。LED0 | LED3 のように複数も選べる */
#define BLINK_INTERVAL_MS   500         /* 点灯と消灯を切り替える間隔 */

/* スイッチ */
#define SWITCH_POLL_MS      5           /* 読み取る間隔 */
#define SWITCH_DEBOUNCE_MS  20          /* この時間続けて同じ状態なら、押した／離したと判断する */

/* シリアル (USBシリアル G1CUSB0) */
#define UART_BAUD           115200UL    /* PC側も同じ値にする */
#define LOG_BUFFER_BYTES    256         /* まだ送っていない文字をためる量 */
#define STARTUP_MESSAGE     "RX65N template start\r\n"

#endif
