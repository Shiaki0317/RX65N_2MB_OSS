/* RX65NのUSB0を、ホスト (機器をつながれる側) として動かす層。レジスタを触るのはusb_host_hw.cだけ */
#ifndef USB_HOST_HW_H
#define USB_HOST_HW_H

#include "usb_defs.h"

#define USB_HOST_ADDRESS_MAX    5u      /* USB回路が扱える、機器のアドレスの最大 */

typedef enum { USB_SPEED_NONE, USB_SPEED_LOW, USB_SPEED_FULL } usb_speed_t;

typedef enum {
    USB_BUSY,               /* 途中 */
    USB_OK,
    USB_STALL,              /* 機器が「対応していない」「止まっている」と答えた */
    USB_ERROR,              /* 機器が答えない、または時間切れ */
    USB_GONE,               /* 途中で機器が外れた */
} usb_result_t;

/* 1回の転送の結果。頼む側が用意し、resultがUSB_BUSY以外になるまで残しておく */
typedef struct {
    volatile usb_result_t result;
    volatile size_t       len;          /* 受け取った、または送った長さ */
} usb_transfer_t;

/* ---- 上の層から呼ぶ関数 ----
 * usb_os_lock()で割り込みを止めた状態で呼ぶ (init、vbus、overcurrentを除く) */
bool        usb_host_hw_init(void);             /* ジャンパがデバイス用の位置ならfalse */
void        usb_host_hw_vbus(bool on);          /* USB0_1の5V */
bool        usb_host_hw_overcurrent(void);
void        usb_host_hw_reset(bool on);         /* コネクタに直接つながった機器をリセットする。50ms後に戻す */
usb_speed_t usb_host_hw_speed(void);            /* リセットした後に分かる */
bool        usb_host_hw_stopped(void);          /* 通信の異常で、回路がバスを止めた */
void        usb_host_hw_detach(void);           /* 機器が抜けたことにして、次の接続を待つ */
void        usb_host_hw_set_speed(uint8_t addr, usb_speed_t speed);     /* このアドレスの機器の速さ */
void        usb_host_hw_low_speed(bool use);    /* 低速の機器があるときの設定。ハブの先にあるときも要る */

/* 要求を送り、データ (機器→ホストだけ) を受け取り、完了を確かめるまでを行う。同時に1つだけ */
void        usb_host_hw_control(usb_transfer_t *t, uint8_t addr, uint8_t ep0_size, const usb_setup_t *setup, void *buf);
void        usb_host_hw_control_abort(usb_result_t result);

uint8_t     usb_host_hw_open(uint8_t addr, uint8_t ep, uint8_t type, uint16_t size, uint8_t interval_ms);  /* パイプの番号。空きがなければ0 */
void        usb_host_hw_close(uint8_t addr);    /* この機器のパイプをすべて返す。途中の転送はUSB_GONEで終わる */
void        usb_host_hw_start(usb_transfer_t *t, uint8_t pipe, void *buf, size_t len);
void        usb_host_hw_abort(uint8_t pipe, usb_result_t result);
void        usb_host_hw_clear_toggle(uint8_t pipe);     /* パケットの順番 (DATA0/1) を最初に戻す */

/* ---- 割り込みの中から呼び返す関数 (usb_host.cが用意する) ---- */
void        usb_host_on_port(bool attached);    /* コネクタに機器がつながった/抜けた */

#endif
