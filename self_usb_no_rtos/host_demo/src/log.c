/* シリアルへの記録。1文字送るのに約87usかかるので、ためておき、1周に1文字ずつ送る */
#include <string.h>
#include "app_config.h"
#include "board.h"
#include "log.h"

static char s_log_buffer[LOG_BUFFER_BYTES];     /* 輪のように使う入れ物 */
static unsigned s_log_out;                      /* 次に送る文字の場所 */
static unsigned s_log_count;                    /* まだ送っていない文字の数 */

unsigned log_space(void)
{
    return LOG_BUFFER_BYTES - s_log_count;
}

void app_log(const char *text)
{
    size_t len = strlen(text);

    if (len > log_space()) {
        return;
    }
    for (size_t i = 0; i < len; i++) {
        s_log_buffer[(s_log_out + s_log_count) % LOG_BUFFER_BYTES] = text[i];
        s_log_count++;
    }
}

void log_poll(void)
{
    if (s_log_count > 0 && board_uart_ready()) {
        board_uart_putc(s_log_buffer[s_log_out]);
        s_log_out = (s_log_out + 1) % LOG_BUFFER_BYTES;
        s_log_count--;
    }
}
