#include "demo.h"
#include "board.h"

#define DEBOUNCE_MS 20u

void demo_init(demo_t *d)
{
    *d = (demo_t){ .mode = DEMO_CHASE, .period_ms = 200u };
}

/* 新しく押されたスイッチのマスクを返す */
static uint8_t debounce(demo_t *d, uint8_t sw)
{
    if (sw != d->sw_last) {
        d->sw_last  = sw;
        d->sw_count = 0;
    } else if (d->sw_count < DEBOUNCE_MS && ++d->sw_count == DEBOUNCE_MS) {
        uint8_t pressed = (uint8_t)(sw & ~d->sw_stable);
        d->sw_stable = sw;
        return pressed;
    }
    return 0;
}

static uint8_t pattern(const demo_t *d)
{
    switch (d->mode) {
    case DEMO_CHASE: return (uint8_t)(1u << (d->step % LED_COUNT));
    case DEMO_BLINK: return (d->step & 1u) ? 0x0u : 0xFu;
    default:         return (uint8_t)(d->step & 0xFu);
    }
}

uint8_t demo_tick_1ms(demo_t *d, uint8_t sw)
{
    uint8_t pressed = debounce(d, sw);

    if (pressed & SW1_MASK) {            /* SW1: パターン切り替え */
        d->mode = (d->mode + 1u) % DEMO_MODE_NUM;
        d->step = 0;
        d->elapsed_ms = 0;
    }
    if (pressed & SW2_MASK) {            /* SW2: 速度 200 -> 100 -> 50 -> 200ms */
        d->period_ms = (d->period_ms <= 50u) ? 200u : d->period_ms / 2u;
    }
    if (pressed & SW3_MASK) {            /* SW3: 一時停止／再開 */
        d->paused ^= 1u;
    }
    if (!d->paused && ++d->elapsed_ms >= d->period_ms) {
        d->elapsed_ms = 0;
        d->step++;
    }
    return pattern(d);
}
