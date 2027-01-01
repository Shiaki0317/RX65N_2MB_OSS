/* RTOSあり (FreeRTOS) でホストを使うときの、usb_os.hの中身と、待つ関数 */
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "usb_host_rtos.h"
#include "usb_os.h"

/* 割り込みの中でセマフォを使うので、FreeRTOSが許すレベルを超えてはならない。
 * 同じ値にしておくと、taskENTER_CRITICALでUSB割り込みも止まる */
_Static_assert(USB_OS_INTERRUPT_PRIORITY <= configMAX_SYSCALL_INTERRUPT_PRIORITY,
               "USB interrupt priority is too high for FreeRTOS");

static SemaphoreHandle_t s_event;       /* ホストではUSBのタスクが1つなので、出来事を区別しない */

void usb_os_init(void)
{
    static StaticSemaphore_t memory;

    s_event = xSemaphoreCreateBinaryStatic(&memory);
}

uint32_t usb_os_lock(void)
{
    taskENTER_CRITICAL();
    return 0;                           /* 入れ子の数はカーネルが覚えている */
}

void usb_os_unlock(uint32_t key)
{
    (void)key;
    taskEXIT_CRITICAL();
}

void usb_os_notify(usb_event_t event)
{
    BaseType_t woken = pdFALSE;

    (void)event;
    (void)xSemaphoreGiveFromISR(s_event, &woken);
    portYIELD_FROM_ISR(woken);          /* 切り替えは、割り込みから戻った後に起きる */
}

void usb_host_wait(TickType_t timeout)
{
    (void)xSemaphoreTake(s_event, timeout);
}
