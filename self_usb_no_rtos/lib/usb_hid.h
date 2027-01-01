/* キーボードなど、少ない情報を決まった間隔で送る機器 (HID) */
#ifndef USB_HID_H
#define USB_HID_H

#include "usb_device.h"

#define USB_DESC_HID            0x21u
#define USB_DESC_HID_REPORT     0x22u
#define USB_HID_EP_IN           0x81u
#define USB_HID_REPORT_MAX      8u      /* 1回に送る情報の最大の長さ */
#define USB_HID_KEYBOARD_REPORT_LENGTH  63

/* キーボードの情報。同時に押しているキーを6個まで、番号で伝える。0はなし */
typedef struct {
    uint8_t modifiers;          /* Shift、Ctrlなど。ビットごとに1つ */
    uint8_t reserved;
    uint8_t keys[6];
} usb_hid_keyboard_t;

/* キーの番号。USBの規格 (HID Usage Tables) で決まっている */
#define USB_KEY_A               0x04u
#define USB_KEY_ENTER           0x28u
#define USB_KEY_BACKSPACE       0x2Au

extern const usb_class_t usb_hid_class;     /* usb_device_initに渡す */
extern const uint8_t usb_hid_keyboard_report[USB_HID_KEYBOARD_REPORT_LENGTH];  /* レポート記述子: 送るデータの形 */

/* どれも待たずにすぐ戻る。割り込みの中からは呼ばない */
bool    usb_hid_ready(void);                        /* 前の情報をPCが受け取り、次を送れる */
bool    usb_hid_send(const void *report, size_t len);   /* 送れなければfalse */
uint8_t usb_hid_leds(void);                         /* PCが伝えてきたランプの状態。ビット1がCaps Lock */

/* 構成記述子のうち、キーボードの部分 (インターフェース1つ、エンドポイント1つ) */
#define USB_HID_DESC_LENGTH     25
#define USB_HID_KEYBOARD_DESCRIPTOR(itf, str, interval_ms) \
    9, USB_DESC_INTERFACE, (itf), 0, 1, 0x03, 0x01, 0x01, (str),    /* HID、起動時から使える、キーボード */ \
    9, USB_DESC_HID, USB_U16(0x0111), 0, 1, USB_DESC_HID_REPORT, USB_U16(USB_HID_KEYBOARD_REPORT_LENGTH), \
    7, USB_DESC_ENDPOINT, USB_HID_EP_IN, USB_EP_INTERRUPT, USB_U16(USB_HID_REPORT_MAX), (interval_ms)

#endif
