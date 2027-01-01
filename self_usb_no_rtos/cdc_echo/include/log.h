/* シリアルへの記録。すべてメインループから呼ぶ (割り込みの中からは呼ばない) */
#ifndef LOG_H
#define LOG_H

void     app_log(const char *text);     /* 文字列を預ける。待たない。入りきらなければ、その文をまるごと捨てる */
void     log_poll(void);                /* 預かった文字を、送れるときに1文字だけ送る。毎周呼ぶ */
unsigned log_space(void);               /* 空いている文字数 */

#endif
