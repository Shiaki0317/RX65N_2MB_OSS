/* RTOSなしのときの、usb_os.hの中身 */
#include "usb_os.h"

#define PSW_I   0x00010000u             /* 割り込みを受け付けている */

void usb_os_init(void)
{
}

uint32_t usb_os_lock(void)
{
    uint32_t psw = (uint32_t)__builtin_rx_mvfc(0);

    __builtin_rx_clrpsw('I');
    return psw & PSW_I;
}

/* もともと禁止されていたなら、禁止のままにする (起動の途中など) */
void usb_os_unlock(uint32_t key)
{
    if (key != 0) {
        __builtin_rx_setpsw('I');
    }
}

/* 待っているタスクはない。メインループが毎周、自分で状態を見る */
void usb_os_notify(usb_event_t event)
{
    (void)event;
}
