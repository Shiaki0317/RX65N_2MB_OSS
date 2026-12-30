/* Renesas Starter Kit+ for RX65N-2MB (R5F565NEDDFC) ボード定義 */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

#define BOARD_XTAL_HZ   24000000UL
#define BOARD_ICLK_HZ  120000000UL
#define BOARD_PCLKB_HZ  60000000UL

/* LED。Lowで点灯。LED0 | LED1 のように組み合わせて使う */
#define LED0    0x01u           /* 緑 P73 */
#define LED1    0x02u           /* 橙 PG7 */
#define LED2    0x04u           /* 赤 PG6 */
#define LED3    0x08u           /* 赤 PG5 */
#define LED_ALL 0x0Fu

#define SW1_MASK 0x01u          /* P03 (押すとLow) */
#define SW2_MASK 0x02u          /* P05 */
#define SW3_MASK 0x04u          /* P07 */

void     board_init(void);               /* クロック・GPIO・1msタイマ・UART。割り込みは許可しない */
void     board_irq_enable(void);         /* 割り込みを受け付ける */
void     board_irq_disable(void);        /* 割り込みを待たせる。短い間だけ使う */

uint32_t board_millis(void);             /* 起動してからの時間 (ms)。約49日で0に戻る */
bool     board_every(uint32_t *last, uint32_t interval_ms);  /* 間隔がたつたびに1回だけtrue。lastは呼ぶ側が覚える */

void     board_led_on(uint8_t mask);     /* 指定したLEDだけを変える */
void     board_led_off(uint8_t mask);
void     board_led_toggle(uint8_t mask);
void     board_led_write(uint8_t mask);  /* 4つすべてを指定の状態にする */
uint8_t  board_led_state(void);
uint8_t  board_sw_read(void);            /* SWx_MASKの論理和, 1=押下 */

bool     board_uart_ready(void);         /* 次の1文字を送れる */
void     board_uart_putc(char c);        /* SCI8 -> USBシリアル, 115200 8N1。送れるときだけ呼ぶ */

#endif
