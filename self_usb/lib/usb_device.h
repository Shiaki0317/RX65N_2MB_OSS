/* USBデバイスに共通の処理 (標準要求への返事、接続の状態) */
#ifndef USB_DEVICE_H
#define USB_DEVICE_H

#include "usb_defs.h"

/* PCに送る自己紹介。アプリが用意する */
typedef struct {
    const uint8_t     *device;          /* デバイス記述子 */
    const uint8_t     *configuration;   /* 構成記述子 (インターフェースなどを含む全体) */
    const char *const *strings;         /* 文字列。[0]は使わない。ASCIIで31文字まで */
    uint8_t            string_count;
} usb_descriptors_t;

/* 機器の種類 (CDCなど) ごとの処理。すべて割り込みの中から呼ばれる */
typedef struct {
    void (*on_configured)(bool configured);             /* 使える状態になった / 使えなくなった */
    bool (*on_setup)(const usb_setup_t *setup);         /* 種類ごとの要求。falseなら「対応していない」と答える */
    bool (*on_ep0_received)(const usb_setup_t *setup);  /* usb_device_receiveで頼んだデータがそろった */
    void (*on_endpoint)(uint8_t ep);                    /* OUT: 届いた / IN: 空きができた */
} usb_class_t;

typedef enum {
    USB_DETACHED,           /* ケーブルがない */
    USB_ATTACHED,           /* ケーブルはあるが、PCの認識が済んでいない */
    USB_CONFIGURED,         /* PCに認識された。通信できる */
    USB_SUSPENDED,          /* 認識された後、PCが休止している */
} usb_state_t;

/* ---- アプリから呼ぶ ---- */
bool        usb_device_init(const usb_descriptors_t *descriptors, const usb_class_t *class_driver);
usb_state_t usb_device_state(void);
void        usb_device_attach(bool attach);     /* falseで切り離し、trueで戻す。ケーブルを抜き差ししたのと同じ */
bool        usb_device_wakeup(void);    /* 休止中のPCを起こす。休止中でないか、PCが許していなければfalse */

/* ---- クラスのon_setupの中から呼ぶ ---- */
void usb_device_reply(const usb_setup_t *setup, const void *data, size_t len);   /* PCが求めた長さまで返す */
void usb_device_receive(void *buf, size_t len);
void usb_device_ack(void);

#endif
