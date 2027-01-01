/* RX65NのUSB0を動かす層。レジスタを触るのはusb_hw.cだけ */
#ifndef USB_HW_H
#define USB_HW_H

#include "usb_defs.h"

/* ---- 上の層 (usb_device.c) から呼ぶ関数 ----
 * 割り込みの中か、usb_os_lock()で割り込みを止めた状態で呼ぶ (usb_hw_initを除く) */
bool   usb_hw_init(void);                                /* 回路を起動し、ケーブルがあれば接続を知らせる */
void   usb_hw_attach(bool attach);                       /* falseにすると、PCからは抜かれたように見える */
void   usb_hw_wakeup(void);                              /* 休止中のPCに「起きて」の信号を送る */

void   usb_hw_ep0_send(const void *data, size_t len, bool zlp);  /* 要求への返事。zlp: 最後に長さ0のパケットを付ける */
void   usb_hw_ep0_receive(void *buf, size_t len);        /* 要求に続くデータを受け取る。終わるとusb_device_on_ep0_received */
void   usb_hw_ep0_ack(void);                             /* データのない要求に「完了」と答える */
void   usb_hw_ep0_stall(void);                           /* 「対応していない」と答える */

bool   usb_hw_ep_open(uint8_t ep, uint8_t type, uint16_t size);
void   usb_hw_ep_close_all(void);
int    usb_hw_ep_read(uint8_t ep, void *buf, size_t space);      /* 1パケット読む。なければ-1、入りきらなければ-1 (残す) */
bool   usb_hw_ep_write(uint8_t ep, const void *data, size_t len); /* 1パケット預ける。空きがないか、停止中ならfalse */
void   usb_hw_ep_flush(uint8_t ep);                      /* 回路にたまっているパケットを捨てる */
void   usb_hw_ep_stall(uint8_t ep);
void   usb_hw_ep_clear_stall(uint8_t ep);                /* 停止を解き、パケットの順番 (DATA0/1) を最初に戻す */
bool   usb_hw_ep_is_open(uint8_t ep);
bool   usb_hw_ep_is_stalled(uint8_t ep);

/* ---- 割り込みの中から呼び返す関数 (usb_device.cが用意する) ---- */
void   usb_device_on_vbus(bool present);                 /* ケーブルの5Vが現れた/消えた */
void   usb_device_on_reset(void);                        /* PCが最初からやり直しを求めた */
void   usb_device_on_suspend(bool suspended);
void   usb_device_on_setup(const usb_setup_t *setup);    /* 要求が届いた。ep0_*のどれかで必ず答える */
bool   usb_device_on_ep0_received(void);                 /* falseを返すと「対応していない」と答える */
void   usb_device_on_endpoint(uint8_t ep);               /* OUT: 届いた / IN: 空きができた */

#endif
