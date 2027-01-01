/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "queue.h"
#include "usb_descriptors.h"
#include "usb_rtos.h"

#define LOG_QUEUE_LENGTH 8

/* ---- LEDの点滅 ---- */

TASK_MEMORY(blink_task, 256);

static void blink_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        board_led_toggle(BLINK_LEDS);
        xTaskDelayUntil(&last, pdMS_TO_TICKS(BLINK_INTERVAL_MS));
    }
}

/* ---- USB (仮想シリアルポート) ---- */

TASK_MEMORY(usb_task, 512);

/* 受け取った文字を返す。返し終わるまで次を読まないので、PCが速く送っても失われない */
static void usb_task(void *arg)
{
    static uint8_t buf[256];

    (void)arg;
    for (;;) {
        size_t n = usb_cdc_read_wait(buf, sizeof(buf), portMAX_DELAY);
        (void)usb_cdc_write_wait(buf, n, portMAX_DELAY);
    }
}

TASK_MEMORY(state_task, 256);

/* PCに認識されたか、切断されたか、休止しているかを見張る */
static void state_task(void *arg)
{
    usb_state_t state = USB_DETACHED;
    bool mounted = false;

    (void)arg;
    for (;;) {
        bool now = state == USB_CONFIGURED || state == USB_SUSPENDED;
        if (now && !mounted) {
            board_led_on(USB_LED);
            app_log("USB: mounted\r\n");
        } else if (!now && mounted) {
            board_led_off(USB_LED);
            app_log("USB: unmounted\r\n");
        }
        mounted = now;
        if (state == USB_SUSPENDED) {
            board_led_on(SUSPEND_LED);
        } else {
            board_led_off(SUSPEND_LED);
        }
        state = usb_device_wait_change(state, portMAX_DELAY);
    }
}

TASK_MEMORY(wakeup_task, 256);

/* PCの休止中にスイッチが押されたら、PCを起こす */
static void wakeup_task(void *arg)
{
    bool before = true;

    (void)arg;
    for (;;) {
        bool pressed = (board_sw_read() & WAKEUP_SW) != 0;
        if (pressed && !before && usb_device_wakeup()) {
            app_log("USB: wakeup\r\n");
        }
        before = pressed;
        vTaskDelay(pdMS_TO_TICKS(WAKEUP_POLL_MS));
    }
}

/* ---- シリアルへの送信 ---- */

static QueueHandle_t s_log_queue;

/* 送信はlog_taskに任せ、呼んだタスクは待たない。キューが満杯なら捨てる */
void app_log(const char *text)
{
    (void)xQueueSend(s_log_queue, &text, 0);
}

TASK_MEMORY(log_task, 256);

static void log_task(void *arg)
{
    const char *text;

    (void)arg;
    for (;;) {
        if (xQueueReceive(s_log_queue, &text, portMAX_DELAY) == pdTRUE) {
            board_uart_puts(text);
        }
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    static StaticQueue_t queue;
    static uint8_t buffer[LOG_QUEUE_LENGTH * sizeof(const char *)];

    s_log_queue = xQueueCreateStatic(LOG_QUEUE_LENGTH, sizeof(const char *), buffer, &queue);
    app_log(STARTUP_MESSAGE);

    /* USB割り込みは、スケジューラが動き始めるまで待たされる */
    if (!usb_device_init(&usb_descriptors, &usb_cdc_class)) {
        rtos_fault("usb_device_init", 0);
    }
    TASK_START(blink_task, BLINK_PRIORITY);
    TASK_START(usb_task, USB_PRIORITY);
    TASK_START(state_task, USB_PRIORITY);
    TASK_START(wakeup_task, BLINK_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
