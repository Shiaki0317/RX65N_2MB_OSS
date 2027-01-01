/* 途中で待つ関数を、上から順に読める形で書くための道具 (コルーチン)
 *
 * 待つ間は関数から戻り、次に呼ばれたときに、待っていた所から続ける。最後まで進むとtrueを返す。
 *
 *     static bool blink(void)
 *     {
 *         CO_BEGIN(&s_co);
 *         led_on();
 *         CO_WAIT(&s_co, now() - s_start >= 100);      条件が成り立つまで、ここでfalseを返して戻る
 *         led_off();
 *         CO_END(&s_co);
 *     }
 *
 * 守ること: 待つ前後で使う値は、普通のローカル変数に入れない (戻ると消える)。1行にCO_WAITを2つ書かない。
 * 中でswitchを使うときは、その中で待たない。
 */
#ifndef USB_CO_H
#define USB_CO_H

#include <stdbool.h>

typedef struct { int line; } co_t;      /* 続きを始める行。0なら最初から */

#define CO_BEGIN(co)        switch ((co)->line) { case 0:
#define CO_WAIT(co, cond) \
    do { \
        (co)->line = __LINE__; \
        __attribute__((fallthrough)); \
        case __LINE__: \
        if (!(cond)) { return false; } \
    } while (0)
/* 1つのマクロの中で2回待つとき用。行番号が重ならないよう、負の番号を使う */
#define CO_WAIT2(co, cond) \
    do { \
        (co)->line = -__LINE__; \
        __attribute__((fallthrough)); \
        case -__LINE__: \
        if (!(cond)) { return false; } \
    } while (0)
#define CO_RETURN(co)       do { (co)->line = 0; return true; } while (0)   /* 途中で終える */
#define CO_END(co)          } (co)->line = 0; return true

#endif
