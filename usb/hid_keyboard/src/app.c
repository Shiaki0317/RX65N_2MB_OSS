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

/* ---- USB (キーボード) ---- */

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

/* PCがキーの情報を受け取った */
void tud_hid_report_complete_cb(uint8_t instance, const uint8_t *report, uint16_t len)
{
    (void)instance;
    (void)len;
    app_log(((const hid_keyboard_report_t *)report)->keycode[0] ? "KEY: down\r\n" : "KEY: up\r\n");
}

/* PCから今の状態を直接聞かれたとき。0を返すと「対応していない」と答える */
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t *buffer,
                               uint16_t reqlen)
{
    (void)instance;
    (void)report_id;
    (void)type;
    (void)buffer;
    (void)reqlen;
    return 0;
}

/* PCからCaps Lockなどのランプの状態が届いたとき。使わない */
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, const uint8_t *buffer,
                           uint16_t bufsize)
{
    (void)instance;
    (void)report_id;
    (void)type;
    (void)buffer;
    (void)bufsize;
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

/* ---- スイッチ ---- */

volatile uint8_t g_key_sw1 = KEY_SW1;   /* make test-hwは、文字が入力されないコードに差し替えて検証する */

/* 「押している／離している」をPCに伝える。送れなければfalse */
static bool send_key(bool down)
{
    uint8_t keys[6] = { down ? g_key_sw1 : 0 };

    return tud_hid_ready() && tud_hid_keyboard_report(0, 0, keys);
}

TASK_MEMORY(switch_task, 256);

static void switch_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    bool stable = false, previous = false;
    bool sent = false;              /* PCに最後に伝えた状態 */
    uint32_t same_ms = 0;

    (void)arg;
    for (;;) {
        bool now = (board_sw_read() & SW1_MASK) != 0;

        same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
        previous = now;
        if (same_ms >= SWITCH_DEBOUNCE_MS) {
            stable = now;
        }

        /* 送れるまで毎回試すので、「離した」が伝わらずに文字が入力され続けることはない */
        if (!tud_mounted()) {
            sent = false;           /* 抜かれると、PCはキーが離されたとみなす */
        } else if (stable != sent && send_key(stable)) {
            sent = stable;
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
    TASK_START(usb_task, USB_PRIORITY);
    TASK_START(switch_task, SWITCH_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
