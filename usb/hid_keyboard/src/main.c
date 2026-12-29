/* 起動と異常時の停止。通常は変更しない (アプリはapp.cに書く) */
#include "app.h"
#include "board.h"

#define BOOT_MAGIC 0x52583635u

volatile uint32_t g_boot_magic = BOOT_MAGIC;  /* .dataがROMから正しく転送されたかの確認用 */
const char *volatile g_fault_what;            /* 異常停止の理由。正常ならNULL */
volatile int g_fault_line;

int main(void)
{
    while (g_boot_magic != BOOT_MAGIC) { }    /* 転送に失敗していればここで停止 */

    board_init();
    app_init();
    vTaskStartScheduler();                    /* 割り込みはここで許可される。戻らない */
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
