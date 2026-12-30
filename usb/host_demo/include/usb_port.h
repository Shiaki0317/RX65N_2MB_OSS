#ifndef USB_PORT_H
#define USB_PORT_H

#include <stdbool.h>

/* board_initの後、tusb_initの前に呼ぶ。J16がデバイス用の位置だと分かった場合はfalse */
bool usb_port_init(void);

void usb_port_vbus(bool on);        /* USB0_1に5Vを出す、止める */
bool usb_port_overcurrent(void);    /* 電流が多すぎると、電源スイッチICが知らせている */
bool usb_port_poll(void);           /* 5msごとに呼ぶ。バスが止まっていたらtrue。5Vの入れ直しが要る */

#endif
