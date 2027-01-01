/* USBキーボード (ホスト側)。届いたキーはusb_host_app_tのon_keysで知らせる */
#ifndef USB_HOST_HID_H
#define USB_HOST_HID_H

#include "usb_host.h"

/* キーの番号を、英語キーボードの文字にする。Enterは'\r'、BackSpaceは'\b'。文字がなければ'\0' */
char usb_host_key_char(uint8_t key, bool shift);

#define USB_KEY_SHIFT_MASK  0x22u       /* modifiersのうち、左右のShift */

#endif
