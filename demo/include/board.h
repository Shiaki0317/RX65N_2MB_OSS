/* Renesas Starter Kit+ for RX65N-2MB (R5F565NEDDFC) ボード定義 */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

#define BOARD_XTAL_HZ   24000000UL
#define BOARD_ICLK_HZ  120000000UL
#define BOARD_PCLKB_HZ  60000000UL

#define LED_COUNT 4u            /* LED0=P73 LED1=PG7 LED2=PG6 LED3=PG5 (Lowで点灯) */

#define SW1_MASK 0x01u          /* P03 (押すとLow) */
#define SW2_MASK 0x02u          /* P05 */
#define SW3_MASK 0x04u          /* P07 */

void     board_init(void);               /* クロック・GPIO・1msタイマ・UART */
void     board_led_write(uint8_t mask);  /* bit0=LED0 ... bit3=LED3, 1=点灯 */
uint8_t  board_led_read(void);           /* 端子レベルを読み戻した点灯状態 */
uint8_t  board_sw_read(void);            /* SWx_MASKの論理和, 1=押下 */
uint32_t board_millis(void);
void     board_uart_puts(const char *s); /* SCI8 -> USBシリアル, 115200 8N1 */

#endif
