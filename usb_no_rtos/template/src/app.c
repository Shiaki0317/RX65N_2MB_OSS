/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "log.h"

/* ---- LEDの点滅 ---- */

static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}

/* ---- スイッチ ---- */

/* 押した／離した瞬間に1回だけ呼ばれる */
static void on_switch(uint8_t pressed, uint8_t released)
{
    (void)released;
    if (pressed & SW1_MASK) {
        board_led_toggle(LED1);
        app_log("SW1\r\n");
    }
    if (pressed & SW2_MASK) {
        board_led_toggle(LED2);
        app_log("SW2\r\n");
    }
    if (pressed & SW3_MASK) {
        board_led_toggle(LED3);
        app_log("SW3\r\n");
    }
}

static void switch_poll(void)
{
    static uint32_t last, same_ms;
    static uint8_t stable, previous;
    uint8_t now;

    if (!board_every(&last, SWITCH_POLL_MS)) {
        return;
    }
    now = board_sw_read();
    same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
    previous = now;
    if (now != stable && same_ms >= SWITCH_DEBOUNCE_MS) {
        uint8_t changed = now ^ stable;
        stable = now;
        on_switch(changed & now, changed & (uint8_t)~now);
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
}

/* どの処理も、することがなければすぐ戻る。ここで待つと、すべてが止まる */
void app_loop(void)
{
    switch_poll();
    blink_poll();
    log_poll();
}
