/* RTOSの有無による違いを閉じ込める層。RTOSありはusb_rtos.c、なしはusb_bare.cが中身を用意する */
#ifndef USB_OS_H
#define USB_OS_H

#include <stdint.h>

#define USB_OS_INTERRUPT_PRIORITY   4       /* USB0割り込みの優先レベル */

typedef enum {
    USB_EVENT_STATE,        /* PCとの接続の状態が変わった */
    USB_EVENT_RX,           /* データが届いた */
    USB_EVENT_TX,           /* 送信の入れ物に空きができた */
    USB_EVENT_COUNT,
} usb_event_t;

void     usb_os_init(void);
uint32_t usb_os_lock(void);             /* USB割り込みを待たせる。戻り値はunlockに渡す */
void     usb_os_unlock(uint32_t key);
void     usb_os_notify(usb_event_t event);  /* 割り込みの中か、lockした状態で呼ばれる */

#endif
