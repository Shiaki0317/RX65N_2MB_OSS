/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "queue.h"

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

/* ---- スイッチ ---- */

/* 押した／離した瞬間に1回だけ呼ばれる */
static void on_switch(uint8_t pressed, uint8_t released)
{
    (void)released;
    if (pressed & SW1_MASK) {
        board_led_toggle(LED1);
        app_log("SW1\r\n");
    }
    if (pressed & SW2_MASK) {
        board_led_toggle(LED2);
        app_log("SW2\r\n");
    }
    if (pressed & SW3_MASK) {
        board_led_toggle(LED3);
        app_log("SW3\r\n");
    }
}

TASK_MEMORY(switch_task, 256);

static void switch_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    uint8_t stable = 0, previous = 0;
    uint32_t same_ms = 0;

    (void)arg;
    for (;;) {
        uint8_t now = board_sw_read();

        same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
        previous = now;
        if (now != stable && same_ms >= SWITCH_DEBOUNCE_MS) {
            uint8_t changed = now ^ stable;
            stable = now;
            on_switch(changed & now, changed & (uint8_t)~now);
        }
        xTaskDelayUntil(&last, pdMS_TO_TICKS(SWITCH_POLL_MS));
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

    TASK_START(blink_task, BLINK_PRIORITY);
    TASK_START(switch_task, SWITCH_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
