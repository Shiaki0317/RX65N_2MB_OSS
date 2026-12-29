#include "FreeRTOS.h"
#include "task.h"
#include "board.h"
#include "demo.h"

#define BOOT_MAGIC 0x52583635u

#define DEMO_PRIORITY    2          /* 周期を守るため、メッセージ送信より優先する */
#define MESSAGE_PRIORITY 1
#define STACK_WORDS      256        /* 1KB */

demo_t g_demo;                    /* デバッガから観察しやすいようグローバルに置く */
volatile uint8_t g_led_mask;
volatile uint32_t g_boot_magic = BOOT_MAGIC;  /* .dataがROMから正しく転送されたかの確認用 */

const char *volatile g_fault_what;            /* 異常停止の理由。正常ならNULL */
volatile int g_fault_line;

static StaticTask_t s_demo_tcb, s_message_tcb;
static StackType_t s_demo_stack[STACK_WORDS], s_message_stack[STACK_WORDS];

/* 1msごとにスイッチを読み、LEDを更新する */
static void demo_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        xTaskDelayUntil(&last, pdMS_TO_TICKS(1));
        g_led_mask = demo_tick_1ms(&g_demo, board_sw_read());
        board_led_write(g_led_mask);
    }
}

/* 起動メッセージを1回だけ送って終わる */
static void message_task(void *arg)
{
    (void)arg;
    board_uart_puts("\r\nRSK+ RX65N-2MB demo (GCC for RX)\r\n"
                    "SW1: pattern  SW2: speed  SW3: pause\r\n");
    vTaskDelete(NULL);
}

int main(void)
{
    while (g_boot_magic != BOOT_MAGIC) { }   /* 転送に失敗していればここで停止 */

    board_init();
    demo_init(&g_demo);

    xTaskCreateStatic(demo_task, "demo", STACK_WORDS, NULL, DEMO_PRIORITY,
                      s_demo_stack, &s_demo_tcb);
    xTaskCreateStatic(message_task, "message", STACK_WORDS, NULL, MESSAGE_PRIORITY,
                      s_message_stack, &s_message_tcb);
    vTaskStartScheduler();                   /* 割り込みはここで許可される。戻らない */
    rtos_fault("scheduler", 0);
}

/* 異常時はここで停止する。デバッガで一時停止するとg_fault_whatで理由が分かる */
void rtos_fault(const char *what, int line)
{
    __builtin_rx_clrpsw('I');
    g_fault_line = line;
    g_fault_what = what;
    for (;;) { }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    rtos_fault(name, 0);
}
