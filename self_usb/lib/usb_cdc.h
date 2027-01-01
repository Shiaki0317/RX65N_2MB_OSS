/* 仮想シリアルポート (CDC ACM) */
#ifndef USB_CDC_H
#define USB_CDC_H

#include "usb_device.h"

#define USB_CDC_BUFFER_SIZE     512u    /* 受信と送信の入れ物。2のべき乗で、64より大きくする */

/* エンドポイントの番号。下の記述子のマクロと、usb_cdc.cが使う */
#define USB_CDC_EP_NOTIFY       0x81u
#define USB_CDC_EP_OUT          0x02u
#define USB_CDC_EP_IN           0x82u

/* PCがシリアルポートに設定した値。通信の速さには影響しない */
typedef struct __attribute__((packed)) {
    uint32_t baud;
    uint8_t  stop_bits;         /* 0=1ビット, 1=1.5ビット, 2=2ビット */
    uint8_t  parity;            /* 0=なし, 1=奇数, 2=偶数 */
    uint8_t  data_bits;
} usb_cdc_line_coding_t;

extern const usb_class_t usb_cdc_class;     /* usb_device_initに渡す */

/* どれも待たずにすぐ戻る。割り込みの中からは呼ばない。読む側と書く側は、それぞれ1か所にする */
size_t usb_cdc_read(void *buf, size_t size);            /* 届いている分だけ読む。なければ0 */
size_t usb_cdc_write(const void *data, size_t len);     /* 入るだけ預け、預けた長さを返す。未認識なら0 */
size_t usb_cdc_write_space(void);                       /* いま預けられる長さ。未認識なら0 */
bool   usb_cdc_is_open(void);                           /* PCのソフトがポートを開いている (DTR) */
usb_cdc_line_coding_t usb_cdc_line_coding(void);

/* 構成記述子のうち、CDCの部分 (インターフェース2つ、エンドポイント3つ) */
#define USB_CDC_DESC_LENGTH     66
#define USB_CDC_DESCRIPTOR(itf, str) \
    /* この2つのインターフェースは1組 */ \
    8, USB_DESC_IAD, (itf), 2, 0x02, 0x02, 0x00, (str), \
    /* 制御用: CDC, ACM */ \
    9, USB_DESC_INTERFACE, (itf), 0, 1, 0x02, 0x02, 0x00, (str), \
    5, USB_DESC_CS_INTERFACE, 0x00, USB_U16(0x0110),    /* CDC 1.10 */ \
    5, USB_DESC_CS_INTERFACE, 0x01, 0, (itf) + 1,       /* 通話の管理: しない */ \
    4, USB_DESC_CS_INTERFACE, 0x02, 0x02,               /* 通信速度とDTRの設定に対応 */ \
    5, USB_DESC_CS_INTERFACE, 0x06, (itf), (itf) + 1,   /* 制御用とデータ用の組 */ \
    7, USB_DESC_ENDPOINT, USB_CDC_EP_NOTIFY, USB_EP_INTERRUPT, USB_U16(16), 16, \
    /* データ用 */ \
    9, USB_DESC_INTERFACE, (itf) + 1, 0, 2, 0x0A, 0x00, 0x00, 0, \
    7, USB_DESC_ENDPOINT, USB_CDC_EP_OUT, USB_EP_BULK, USB_U16(USB_BULK_SIZE), 0, \
    7, USB_DESC_ENDPOINT, USB_CDC_EP_IN, USB_EP_BULK, USB_U16(USB_BULK_SIZE), 0

#endif
