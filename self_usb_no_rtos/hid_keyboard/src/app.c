/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "log.h"
#include "usb_descriptors.h"
#include "usb_hid.h"

/* ---- LEDの点滅 ---- */

static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}

/* ---- USB (接続の状態) ---- */

/* PCに認識されたか、切断されたかを見張る */
static void state_poll(void)
{
    static bool mounted;
    usb_state_t state = usb_device_state();
    bool now = state == USB_CONFIGURED || state == USB_SUSPENDED;

    if (now && !mounted) {
        board_led_on(USB_LED);
        app_log("USB: mounted\r\n");
    } else if (!now && mounted) {
        board_led_off(USB_LED);
        app_log("USB: unmounted\r\n");
    }
    mounted = now;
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

static void switch_poll(void)
{
    static uint32_t last;

    if (board_every(&last, SWITCH_POLL_MS)) {
        switch_update();
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
    if (!usb_device_init(&usb_descriptors, &usb_hid_class)) {
        app_fault("usb_device_init", 0);
    }
}

/* どの処理も、することがなければすぐ戻る。USBの要求への返事は割り込みが行うので、ここが遅れても接続は切れない */
void app_loop(void)
{
    state_poll();
    switch_poll();
    blink_poll();
    log_poll();
}
