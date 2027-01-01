#ifndef APP_H
#define APP_H

#include "FreeRTOS.h"
#include "task.h"

void app_init(void);                    /* タスクを登録する。mainから1回呼ばれる */
void app_log(const char *text);         /* シリアルへ送る。待たないので、送りきれなければ捨てる */

/* タスク関数のスタック (単位は4バイト) と管理領域を用意する */
#define TASK_MEMORY(func, words) \
    static StackType_t func##_stack[words]; \
    static StaticTask_t func##_tcb

/* TASK_MEMORYを書いたタスク関数を登録する */
#define TASK_START(func, priority) \
    xTaskCreateStatic(func, #func, sizeof(func##_stack) / sizeof(func##_stack[0]), NULL, \
                      (priority), func##_stack, &func##_tcb)

#endif
