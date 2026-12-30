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

/* 受け取った文字を返す。送信側に空きがない分は読まずに残すので、PCが速く送っても失われない */
static void echo(void)
{
    uint8_t buf[64];
    uint32_t n;

    while ((n = tu_min32(tud_cdc_available(), tud_cdc_write_available())) > 0) {
        n = tud_cdc_read(buf, tu_min32(n, sizeof(buf)));
        tud_cdc_write(buf, n);
    }
    tud_cdc_write_flush();
}

/* PCから文字が届いた */
void tud_cdc_rx_cb(uint8_t itf)
{
    (void)itf;
    echo();
}

/* PCへ送り終えて空きができた。残っていた文字の続きを処理する */
void tud_cdc_tx_complete_cb(uint8_t itf)
{
    (void)itf;
    echo();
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
