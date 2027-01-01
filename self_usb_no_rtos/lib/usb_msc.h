/* USBメモリ (MSC)。PCから見えるディスクの約束だけを受け持ち、中身の読み書きはアプリの関数に任せる */
#ifndef USB_MSC_H
#define USB_MSC_H

#include "usb_device.h"

#define USB_MSC_BLOCK_SIZE      512u    /* PCが読み書きする最小単位 (セクタ) */
#define USB_MSC_EP_OUT          0x01u
#define USB_MSC_EP_IN           0x81u

typedef struct {
    const char *vendor;         /* PCに見せる名前。8文字、16文字、4文字まで */
    const char *product;
    const char *revision;
    uint32_t    block_count;
    /* 割り込みの中から呼ばれるので、待たずに終わること。sizeは64バイトまで。できなければfalse */
    bool (*read)(uint32_t block, uint32_t offset, void *buf, uint32_t size);
    bool (*write)(uint32_t block, uint32_t offset, const void *buf, uint32_t size);
} usb_msc_disk_t;

extern const usb_class_t usb_msc_class;     /* usb_device_initに渡す */

/* ---- アプリから呼ぶ。割り込みの中からは呼ばない ---- */
void usb_msc_init(const usb_msc_disk_t *disk);  /* usb_device_initより先に呼ぶ */
bool usb_msc_is_ejected(void);          /* PCで「取り出し」をした。抜いてよい */
void usb_msc_load(void);                /* 取り出したディスクを入れ直す */

/* 構成記述子のうち、USBメモリの部分 (インターフェース1つ、エンドポイント2つ) */
#define USB_MSC_DESC_LENGTH     23
#define USB_MSC_DESCRIPTOR(itf, str) \
    9, USB_DESC_INTERFACE, (itf), 0, 2, 0x08, 0x06, 0x50, (str),    /* 記憶装置、SCSI命令、バルクだけを使う */ \
    7, USB_DESC_ENDPOINT, USB_MSC_EP_OUT, USB_EP_BULK, USB_U16(USB_BULK_SIZE), 0, \
    7, USB_DESC_ENDPOINT, USB_MSC_EP_IN, USB_EP_BULK, USB_U16(USB_BULK_SIZE), 0

#endif
