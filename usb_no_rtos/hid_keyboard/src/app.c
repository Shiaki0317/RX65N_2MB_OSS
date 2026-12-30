/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "log.h"
#include "tusb.h"
#include "usb_port.h"

/* ---- LEDの点滅 ---- */

static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}

/* ---- USB (キーボード) ---- */

static void usb_start(void)
{
    const tusb_rhport_init_t init = {
        .role  = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };

    usb_port_init();
    if (!tusb_init(0, &init)) {
        app_fault("tusb_init", 0);
    }
}

static const char *s_sending;               /* 送信中の情報の名前 (動作記録用) */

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

static void switch_poll(void)
{
    static uint32_t last, same_ms;
    static uint8_t stable, previous, sent;      /* sent: PCに最後に伝えた状態 */
    uint8_t now;

    if (!board_every(&last, SWITCH_POLL_MS)) {
        return;
    }
    now = board_sw_read();
    same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
    previous = now;
    if (same_ms >= SWITCH_DEBOUNCE_MS) {
        stable = now;
    }

    if (!usb_watch(stable) || !tud_mounted()) {
        sent = 0;                               /* 切断されると、PCはキーが離されたとみなす */
    } else if (stable != sent && send_keys(stable)) {
        sent = stable;                          /* 送れるまで毎回試すので、「離した」が伝わらないことはない */
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
    usb_start();
}

/* どの処理も、することがなければすぐ戻る。ここで待つと、USBも含めてすべてが止まる */
void app_loop(void)
{
    tud_task();                 /* USBの出来事があれば処理する。上の_cb関数はこの中から呼ばれる */
    switch_poll();
    blink_poll();
    log_poll();
}
