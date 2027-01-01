/* RTOSありのときだけ使える、待つ関数。待つ間は他のタスクが動く */
#ifndef USB_RTOS_H
#define USB_RTOS_H

#include "FreeRTOS.h"
#include "usb_cdc.h"

/* 1バイトでも届くまで待ち、届いている分を読む。時間切れなら0。読むタスクは1つにする */
size_t usb_cdc_read_wait(void *buf, size_t size, TickType_t timeout);

/* 全部を預けるまで待つ。時間切れか切断なら、そこまでに預けた長さを返す。書くタスクは1つにする */
size_t usb_cdc_write_wait(const void *data, size_t len, TickType_t timeout);

/* 接続の状態がcurrentから変わるまで待ち、新しい状態を返す。呼ぶタスクは1つにする */
usb_state_t usb_device_wait_change(usb_state_t current, TickType_t timeout);

#endif
