/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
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
static void command_poll(void)
{
    char c;

    /* 続けて届いても他の処理を待たせないよう、1周で64文字までにする */
    for (int i = 0; i < 64 && usb_cdc_write_space() >= REPLY_MAX && usb_cdc_read(&c, 1) == 1; i++) {
        const char *reply = run_command(c);
        if (reply != NULL) {
            (void)usb_cdc_write(reply, strlen(reply));
        }
    }
}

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
    command_poll();
    state_poll();
    blink_poll();
    log_poll();
}
