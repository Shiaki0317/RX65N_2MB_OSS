/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "queue.h"
#include "tusb.h"
#include "usb_port.h"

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

static void usb_task(void *arg)
{
    const tusb_rhport_init_t init = {
        .role  = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };

    (void)arg;
    usb_port_init();
    if (!tusb_init(0, &init)) {
        rtos_fault("tusb_init", 0);
    }
    for (;;) {
        tud_task();             /* USBの出来事を待って処理する。下の_cb関数はこの中から呼ばれる */
    }
}

#define REPLY_MAX 16            /* 返事1つの最大の長さ */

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

/* 届いた文字を1つずつ処理する。返事を書く空きがなければ読まずに残すので、命令も返事も失われない */
static void handle_commands(void)
{
    while (tud_cdc_available() && tud_cdc_write_available() >= REPLY_MAX) {
        const char *reply = run_command((char)tud_cdc_read_char());

        if (reply != NULL) {
            tud_cdc_write_str(reply);
        }
    }
    tud_cdc_write_flush();
}

/* PCから文字が届いた */
void tud_cdc_rx_cb(uint8_t itf)
{
    (void)itf;
    handle_commands();
}

/* PCへ送り終えて空きができた。残っていた文字の続きを処理する */
void tud_cdc_tx_complete_cb(uint8_t itf)
{
    (void)itf;
    handle_commands();
}

/* PCに認識された */
void tud_mount_cb(void)
{
    board_led_on(USB_LED);
    app_log("USB: mounted\r\n");
}

/* 切断された */
void tud_umount_cb(void)
{
    board_led_off(USB_LED);
    app_log("USB: unmounted\r\n");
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
    TASK_START(usb_task, USB_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
