/* RTOSあり (FreeRTOS) のときの、usb_os.hの中身と、待つ関数 */
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "usb_os.h"
#include "usb_rtos.h"

/* 割り込みの中でセマフォを使うので、FreeRTOSが許すレベルを超えてはならない。
 * 同じ値にしておくと、taskENTER_CRITICALでUSB割り込みも止まる */
_Static_assert(USB_OS_INTERRUPT_PRIORITY <= configMAX_SYSCALL_INTERRUPT_PRIORITY,
               "USB interrupt priority is too high for FreeRTOS");

/* 出来事ごとに1つ。待ち始める前に起きた出来事も覚えているので、見逃さない */
static SemaphoreHandle_t s_event[USB_EVENT_COUNT];

void usb_os_init(void)
{
    static StaticSemaphore_t memory[USB_EVENT_COUNT];

    for (unsigned i = 0; i < USB_EVENT_COUNT; i++) {
        s_event[i] = xSemaphoreCreateBinaryStatic(&memory[i]);
    }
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

    (void)xSemaphoreGiveFromISR(s_event[event], &woken);
    portYIELD_FROM_ISR(woken);          /* 切り替えは、割り込みから戻った後に起きる */
}

/* 出来事を待つ。残り時間はtimeoutから引かれる */
static bool wait_event(usb_event_t event, TimeOut_t *start, TickType_t *timeout)
{
    if (xTaskCheckForTimeOut(start, timeout) != pdFALSE) {
        return false;
    }
    (void)xSemaphoreTake(s_event[event], *timeout);
    return true;
}

size_t usb_cdc_read_wait(void *buf, size_t size, TickType_t timeout)
{
    TimeOut_t start;
    size_t n;

    vTaskSetTimeOutState(&start);
    while ((n = usb_cdc_read(buf, size)) == 0 && size > 0) {
        if (!wait_event(USB_EVENT_RX, &start, &timeout)) {
            break;
        }
    }
    return n;
}

static bool usable(void)
{
    usb_state_t state = usb_device_state();

    return state == USB_CONFIGURED || state == USB_SUSPENDED;
}

size_t usb_cdc_write_wait(const void *data, size_t len, TickType_t timeout)
{
    const uint8_t *p = data;
    size_t total = 0;
    TimeOut_t start;

    vTaskSetTimeOutState(&start);
    for (;;) {
        total += usb_cdc_write(p + total, len - total);
        if (total == len || !usable() || !wait_event(USB_EVENT_TX, &start, &timeout)) {
            return total;
        }
    }
}

usb_state_t usb_device_wait_change(usb_state_t current, TickType_t timeout)
{
    TimeOut_t start;
    usb_state_t state;

    vTaskSetTimeOutState(&start);
    while ((state = usb_device_state()) == current) {
        if (!wait_event(USB_EVENT_STATE, &start, &timeout)) {
            break;
        }
    }
    return state;
}
