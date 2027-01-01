/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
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

/* 1文字の命令を実行し、PCへの返事を返す。返事が要らなければNULL */
static const char *run_command(char c)
{
    switch (c) {
    case '1':
        board_led_on(CONTROL_LED);
        return "LED2 on\r\n";
    case '0':
        board_led_off(CONTROL_LED);
        return "LED2 off\r\n";
    case '\r':
    case '\n':
        return NULL;            /* echoコマンドなどが付ける改行は無視する */
    default:
        return "? (0 or 1)\r\n";
    }
}

TASK_MEMORY(usb_task, 512);

/* 届いた文字を1つずつ処理する。返事を預け終わるまで次を読まないので、命令も返事も失われない */
static void usb_task(void *arg)
{
    static char buf[64];

    (void)arg;
    for (;;) {
        size_t n = usb_cdc_read_wait(buf, sizeof(buf), portMAX_DELAY);
        for (size_t i = 0; i < n; i++) {
            const char *reply = run_command(buf[i]);
            if (reply != NULL) {
                (void)usb_cdc_write_wait(reply, strlen(reply), portMAX_DELAY);
            }
        }
    }
}

TASK_MEMORY(state_task, 256);

/* PCに認識されたか、切断されたかを見張る */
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
        state = usb_device_wait_change(state, portMAX_DELAY);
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
    TASK_START(log_task, LOG_PRIORITY);
}
