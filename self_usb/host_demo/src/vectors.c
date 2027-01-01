#include <stdint.h>

typedef void (*vector_t)(void);

extern void reset_handler(void);
extern void vSoftwareInterruptISR(void);   /* FreeRTOSのport.c */
extern void vTickISR(void);
extern void usb0_usbi0_isr(void);         /* lib/usb_host_hw.c */

/* 想定外の例外・割り込みはここで停止する。デバッガで一時停止すると確認できる */
void __attribute__((interrupt)) default_handler(void)
{
    for (;;) { }
}

#define ERASED ((vector_t)0xFFFFFFFFu)

/* 0xFFFFFF80- : 例外ベクタ (EXTB)、末尾0xFFFFFFFCがリセットベクタ */
const vector_t exception_vectors[32] __attribute__((section(".exvectors"), used)) = {
    [0 ... 19] = ERASED,
    [20] = default_handler,     /* 特権命令 */
    [21] = default_handler,     /* アクセス */
    [22] = ERASED,
    [23] = default_handler,     /* 未定義命令 */
    [24] = ERASED,
    [25] = default_handler,     /* 浮動小数点 */
    [26 ... 29] = ERASED,
    [30] = default_handler,     /* NMI */
    [31] = reset_handler,
};

/* 可変ベクタ (INTB) */
const vector_t interrupt_vectors[256] __attribute__((section(".rvectors"), used)) = {
    [0 ... 26] = default_handler,
    [27] = vSoftwareInterruptISR,   /* ICU SWINT: タスク切り替え */
    [28] = vTickISR,                /* CMT0 CMI0: 1msティック */
    [29 ... 184] = default_handler,
    [185] = usb0_usbi0_isr,         /* USB0 USBI0 (選択型割り込みB) */
    [186 ... 255] = default_handler,
};
