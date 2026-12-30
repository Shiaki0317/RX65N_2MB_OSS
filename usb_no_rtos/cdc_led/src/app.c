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

/* ---- USB (仮想シリアルポート) ---- */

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
    blink_poll();
    log_poll();
}
