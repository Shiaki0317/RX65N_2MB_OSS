/* ハードウェアに依存しないデモのロジック */
#ifndef DEMO_H
#define DEMO_H

#include <stdint.h>

typedef enum { DEMO_CHASE, DEMO_BLINK, DEMO_COUNT, DEMO_MODE_NUM } demo_mode_t;

typedef struct {
    uint32_t mode;        /* demo_mode_t */
    uint32_t period_ms;   /* パターンの更新周期 */
    uint32_t elapsed_ms;
    uint32_t step;
    uint32_t paused;
    uint8_t  sw_stable;   /* チャタリング除去後の状態 */
    uint8_t  sw_last;
    uint8_t  sw_count;
} demo_t;

void    demo_init(demo_t *d);
uint8_t demo_tick_1ms(demo_t *d, uint8_t sw);  /* 1msごとに呼ぶ。LEDマスクを返す */

#endif
