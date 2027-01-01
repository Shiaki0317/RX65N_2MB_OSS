/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "log.h"
#include "usb_cdc.h"
#include "usb_descriptors.h"

/* ---- LEDの点滅 ---- */

static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}

/* ---- USB (仮想シリアルポート) ---- */

/* 受け取った文字を返す。返せる分だけ読むので、PCが速く送っても失われない */
static void echo_poll(void)
{
    static uint8_t buf[256];
    size_t space = usb_cdc_write_space();

    if (space > 0) {
        size_t n = usb_cdc_read(buf, space < sizeof(buf) ? space : sizeof(buf));
        (void)usb_cdc_write(buf, n);
    }
}

/* PCに認識されたか、切断されたか、休止しているかを見張る */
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
    if (state == USB_SUSPENDED) {
        board_led_on(SUSPEND_LED);
    } else {
        board_led_off(SUSPEND_LED);
    }
}

/* PCの休止中にスイッチが押されたら、PCを起こす */
static void wakeup_poll(void)
{
    static uint32_t last;
    static bool before = true;

    if (board_every(&last, WAKEUP_POLL_MS)) {
        bool pressed = (board_sw_read() & WAKEUP_SW) != 0;
        if (pressed && !before && usb_device_wakeup()) {
            app_log("USB: wakeup\r\n");
        }
        before = pressed;
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
    if (!usb_device_init(&usb_descriptors, &usb_cdc_class)) {
        app_fault("usb_device_init", 0);
    }
}

/* どの処理も、することがなければすぐ戻る。USBの要求への返事は割り込みが行うので、ここが遅れても接続は切れない */
void app_loop(void)
{
    echo_poll();
    state_poll();
    wakeup_poll();
    blink_poll();
    log_poll();
}
