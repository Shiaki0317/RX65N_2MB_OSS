#include "board.h"
#include "demo.h"

#define BOOT_MAGIC 0x52583635u

demo_t g_demo;                    /* デバッガから観察しやすいようグローバルに置く */
volatile uint8_t g_led_mask;
volatile uint32_t g_boot_magic = BOOT_MAGIC;  /* .dataがROMから正しく転送されたかの確認用 */

int main(void)
{
    uint32_t last;

    while (g_boot_magic != BOOT_MAGIC) { }   /* 転送に失敗していればここで停止 */

    board_init();
    demo_init(&g_demo);
    board_uart_puts("\r\nRSK+ RX65N-2MB demo (GCC for RX)\r\n"
                    "SW1: pattern  SW2: speed  SW3: pause\r\n");

    last = board_millis();
    for (;;) {
        if (board_millis() != last) {
            last++;
            g_led_mask = demo_tick_1ms(&g_demo, board_sw_read());
            board_led_write(g_led_mask);
        }
    }
}
