/* USBの規格で決まっている値と、記述子を書くためのマクロ。マイコンには依存しない */
#ifndef USB_DEFS_H
#define USB_DEFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* PCからの要求 (SETUPパケット、8バイト)。RXもUSBもリトルエンディアンなので、並びは同じ */
typedef struct {
    uint8_t  bmRequestType;     /* 向き | 種類 | 宛先 */
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} usb_setup_t;

#define USB_DIR_IN              0x80u   /* マイコン→PC。エンドポイント番号にも使う */

#define USB_REQ_TYPE_MASK       0x60u
#define USB_REQ_TYPE_STANDARD   0x00u
#define USB_REQ_TYPE_CLASS      0x20u
#define USB_REQ_RECIPIENT_MASK  0x1Fu
#define USB_RECIPIENT_DEVICE    0u
#define USB_RECIPIENT_INTERFACE 1u
#define USB_RECIPIENT_ENDPOINT  2u

/* 標準要求 */
#define USB_REQ_GET_STATUS          0u
#define USB_REQ_CLEAR_FEATURE       1u
#define USB_REQ_SET_FEATURE         3u
#define USB_REQ_SET_ADDRESS         5u
#define USB_REQ_GET_DESCRIPTOR      6u
#define USB_REQ_GET_CONFIGURATION   8u
#define USB_REQ_SET_CONFIGURATION   9u
#define USB_REQ_GET_INTERFACE       10u
#define USB_REQ_SET_INTERFACE       11u
#define USB_FEATURE_ENDPOINT_HALT   0u
#define USB_FEATURE_REMOTE_WAKEUP   1u

/* 記述子の種類 */
#define USB_DESC_DEVICE         1u
#define USB_DESC_CONFIGURATION  2u
#define USB_DESC_STRING         3u
#define USB_DESC_INTERFACE      4u
#define USB_DESC_ENDPOINT       5u
#define USB_DESC_IAD            11u
#define USB_DESC_CS_INTERFACE   0x24u

/* 構成記述子のbmAttributes */
#define USB_ATTR_ALWAYS         0x80u   /* 必ず1にする決まり */
#define USB_ATTR_SELF_POWERED   0x40u   /* 自分の電源で動く */
#define USB_ATTR_REMOTE_WAKEUP  0x20u   /* PCを休止から起こせる */

/* 転送の種類 */
#define USB_EP_BULK             2u
#define USB_EP_INTERRUPT        3u

#define USB_EP0_SIZE            64u
#define USB_BULK_SIZE           64u     /* フルスピードのバルク転送の最大 */

/* 16ビットの値を、記述子のバイト列に下位から並べる */
#define USB_U16(v)  (uint8_t)((v) & 0xFF), (uint8_t)((v) >> 8)

#endif
