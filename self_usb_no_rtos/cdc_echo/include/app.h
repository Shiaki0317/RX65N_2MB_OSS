#ifndef APP_H
#define APP_H

void app_init(void);                    /* 準備をする。mainから1回呼ばれる。割り込みはまだ禁止 */
void app_loop(void);                    /* メインループの1周。mainから何度も呼ばれる。待たずにすぐ戻ること */
void app_fault(const char *what, int line) __attribute__((noreturn));     /* 異常停止 */

#endif
