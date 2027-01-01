/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "queue.h"
#include "usb_descriptors.h"
#include "usb_hid.h"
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

/* ---- USB (接続の状態) ---- */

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

/* ---- キー ---- */

/* 動作記録用の名前。押しているスイッチの組み合わせ (SWx_MASKの和) の順に並べる */
static const char *const s_key_names[] = {
    "KEY: up\r\n",  "KEY: SW1\r\n",     "KEY: SW2\r\n",     "KEY: SW1+SW2\r\n",
    "KEY: SW3\r\n", "KEY: SW1+SW3\r\n", "KEY: SW2+SW3\r\n", "KEY: SW1+SW2+SW3\r\n",
};

static const char *s_sending;               /* 送信中の情報の名前。送っていなければNULL */

volatile uint8_t g_keys[] = { KEY_SW1, KEY_SW2, KEY_SW3 };  /* make test-hwは文字が入力されないコードに替える */

/* 押しているスイッチのキーをPCに送る。前の情報をPCが受け取っていなければfalse */
static bool send_keys(uint8_t held)
{
    usb_hid_keyboard_t report = { 0 };

    for (unsigned i = 0; i < sizeof(g_keys); i++) {
        report.keys[i] = (held & (1u << i)) ? g_keys[i] : 0;
    }
    if (!usb_hid_send(&report, sizeof(report))) {
        return false;
    }
    s_sending = s_key_names[held];
    return true;
}

/* キーを送れない状態が続いたら、USBを切り離してつなぎ直す。5msごとに呼ぶ。切り離している間はfalse */
static bool usb_watch(usb_state_t state, uint8_t held)
{
    static uint32_t off_ms, blocked_ms;
    static bool wanted;                     /* PCに認識されていない間にスイッチが押された */
    bool blocked;

    if (off_ms > 0) {
        off_ms -= SWITCH_POLL_MS;
        if (off_ms == 0) {
            usb_device_attach(true);
        }
        return false;
    }

    /* 認識された後なら、送った情報をPCが受け取りに来ないとき。PCがスリープ中なら正常なので数えない */
    wanted = state == USB_ATTACHED && (wanted || held != 0);
    blocked = wanted || (state == USB_CONFIGURED && !usb_hid_ready());
    blocked_ms = blocked ? blocked_ms + SWITCH_POLL_MS : 0;
    if (blocked_ms < RECONNECT_TIMEOUT_MS) {
        return true;
    }
    app_log("USB: reconnect\r\n");
    blocked_ms = 0;
    wanted = false;
    off_ms = RECONNECT_OFF_MS;
    usb_device_attach(false);
    return false;
}

/* ---- スイッチ ---- */

/* 5msごとに呼ぶ */
static void switch_update(void)
{
    static uint32_t same_ms;
    static uint8_t stable, previous, sent;  /* sent: PCに最後に伝えた状態 */
    usb_state_t state = usb_device_state();
    uint8_t now = board_sw_read();

    same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
    previous = now;
    if (same_ms >= SWITCH_DEBOUNCE_MS) {
        stable = now;
    }

    if (!usb_watch(state, stable) || state == USB_DETACHED || state == USB_ATTACHED) {
        sent = 0;                           /* 切断されると、PCはキーが離されたとみなす */
        s_sending = NULL;
        return;
    }
    if (s_sending != NULL && usb_hid_ready()) {
        app_log(s_sending);                 /* PCが受け取った */
        s_sending = NULL;
    }
    if (stable != sent && send_keys(stable)) {
        sent = stable;                      /* 送れるまで毎回試すので、「離した」が伝わらないことはない */
    }
}

TASK_MEMORY(switch_task, 256);

static void switch_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        switch_update();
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

    /* USB割り込みは、スケジューラが動き始めるまで待たされる */
    if (!usb_device_init(&usb_descriptors, &usb_hid_class)) {
        rtos_fault("usb_device_init", 0);
    }
    TASK_START(blink_task, BLINK_PRIORITY);
    TASK_START(state_task, USB_PRIORITY);
    TASK_START(switch_task, SWITCH_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
