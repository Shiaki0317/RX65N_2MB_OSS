/* RTOSありのホストのときだけ使える、待つ関数 */
#ifndef USB_HOST_RTOS_H
#define USB_HOST_RTOS_H

#include "FreeRTOS.h"

/* USBの出来事があるか、timeoutがたつまで待つ。usb_host_pollを呼ぶタスクだけが呼ぶ */
void usb_host_wait(TickType_t timeout);

#endif
