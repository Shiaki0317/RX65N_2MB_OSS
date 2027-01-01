/* FreeRTOSの設定 (RSK+ RX65N-2MB, GCC/RX600v2ポート) */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "board.h"

/* 時間とスケジューリング */
#define configCPU_CLOCK_HZ                      BOARD_ICLK_HZ
#define configPERIPHERAL_CLOCK_HZ               BOARD_PCLKB_HZ
#define configTICK_RATE_HZ                      1000        /* 1ティック = 1ms */
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                    1
#define configMAX_PRIORITIES                    5
#define configMINIMAL_STACK_SIZE                128         /* 単位は4バイト */
#define configMAX_TASK_NAME_LEN                 12

/* 割り込み優先レベル。FromISR系のAPIは、レベル4以下の割り込みからだけ呼べる */
#define configKERNEL_INTERRUPT_PRIORITY         1
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    4

/* メモリはすべて静的に確保し、ヒープは使わない */
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configKERNEL_PROVIDED_STATIC_MEMORY     1

/* 使う機能 */
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_MUTEXES                       1
#define configUSE_TIMERS                        0
#define configUSE_TRACE_FACILITY                0
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskDelayUntil                 1
#define INCLUDE_uxTaskGetStackHighWaterMark     1

/* 異常の検出。どちらもrtos_fault()で停止する */
#define configCHECK_FOR_STACK_OVERFLOW          2
void rtos_fault(const char *what, int line);
#define configASSERT(x) do { if (!(x)) { rtos_fault(__FILE__, __LINE__); } } while (0)

#endif
