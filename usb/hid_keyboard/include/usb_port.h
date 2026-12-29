#ifndef USB_PORT_H
#define USB_PORT_H

#include <stdbool.h>

void usb_port_init(void);   /* board_initの後、tusb_initの前に呼ぶ */

/* つなぎ直し。ケーブルを抜き挿ししたのと同じように、PCから見えなくし、また見えるようにする */
bool usb_port_powered(void);    /* ケーブルから電源が来ている */
void usb_port_detach(void);
void usb_port_attach(void);

#endif
