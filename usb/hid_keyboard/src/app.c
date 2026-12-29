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

static const char *volatile s_sending;      /* 送信中の情報の名前 (動作記録用) */

/* PCがキーの情報を受け取った */
void tud_hid_report_complete_cb(uint8_t instance, const uint8_t *report, uint16_t len)
{
    (void)instance;
    (void)report;
    (void)len;
    app_log(s_sending);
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

/* ---- キー ---- */

/* 動作記録用の名前。押しているスイッチの組み合わせ (SWx_MASKの和) の順に並べる */
static const char *const s_key_names[] = {
    "KEY: up\r\n",  "KEY: SW1\r\n",     "KEY: SW2\r\n",     "KEY: SW1+SW2\r\n",
    "KEY: SW3\r\n", "KEY: SW1+SW3\r\n", "KEY: SW2+SW3\r\n", "KEY: SW1+SW2+SW3\r\n",
};

volatile uint8_t g_keys[] = { KEY_SW1, KEY_SW2, KEY_SW3 };  /* make test-hwは文字が入力されないコードに替える */

/* 押しているスイッチのキーをPCに送る。前の情報をPCが受け取っていなければfalse */
static bool send_keys(uint8_t held)
{
    uint8_t code[6] = { 0 };

    if (!tud_hid_ready()) {
        return false;
    }
    for (unsigned i = 0; i < sizeof(g_keys); i++) {
        code[i] = (held & (1u << i)) ? g_keys[i] : 0;
    }
    s_sending = s_key_names[held];
    return tud_hid_keyboard_report(0, 0, code);
}

/* キーを送れない状態が続いたら、USBを切り離してつなぎ直す。5msごとに呼ぶ。切り離している間はfalse */
static bool usb_watch(uint8_t held)
{
    static uint32_t off_ms, blocked_ms;
    static bool wanted;                         /* PCに認識されていない間にスイッチが押された */
    bool blocked;

    if (off_ms > 0) {
        off_ms -= SWITCH_POLL_MS;
        if (off_ms == 0) {
            usb_port_attach();
        }
        return false;
    }

    if (tud_mounted()) {
        wanted = false;
        /* 送った情報をPCが受け取りに来ない。PCがスリープ中なら正常なので数えない */
        blocked = !tud_suspended() && !tud_hid_ready();
    } else {
        wanted = usb_port_powered() && (wanted || held != 0);
        blocked = wanted;
    }

    blocked_ms = blocked ? blocked_ms + SWITCH_POLL_MS : 0;
    if (blocked_ms < RECONNECT_TIMEOUT_MS) {
        return true;
    }
    app_log("USB: reconnect\r\n");
    blocked_ms = 0;
    wanted = false;
    off_ms = RECONNECT_OFF_MS;
    usb_port_detach();
    return false;
}

/* ---- スイッチ ---- */

TASK_MEMORY(switch_task, 256);

static void switch_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    uint8_t stable = 0, previous = 0, sent = 0; /* sent: PCに最後に伝えた状態 */
    uint32_t same_ms = 0;

    (void)arg;
    for (;;) {
        uint8_t now = board_sw_read();

        same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
        previous = now;
        if (same_ms >= SWITCH_DEBOUNCE_MS) {
            stable = now;
        }

        if (!usb_watch(stable) || !tud_mounted()) {
            sent = 0;                           /* 切断されると、PCはキーが離されたとみなす */
        } else if (stable != sent && send_keys(stable)) {
            sent = stable;                      /* 送れるまで毎回試すので、「離した」が伝わらないことはない */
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
