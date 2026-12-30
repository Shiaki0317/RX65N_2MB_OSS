/* RX65NのUSB0とTinyUSBをつなぐ部分 (クロック、端子、割り込み) */
#include "board.h"
#include "iodefine.h"
#include "tusb.h"
#include "device/dcd.h"
#include "usb_port.h"

#define SLI_USB0_USBI0  62      /* USB0割り込みの要因番号 */

void usb_port_init(void)
{
    SYSTEM.PRCR.WORD = 0xA503;          /* クロック・モジュールストップの保護解除 */
    SYSTEM.SCKCR2.WORD = 0x0041;        /* USBクロック = PLL 240MHz / 5 = 48MHz */
    (void)SYSTEM.SCKCR2.WORD;
    MSTP(USB0) = 0;                     /* USB0に動作クロックを供給 */
    (void)MSTP(USB0);
    SYSTEM.PRCR.WORD = 0xA500;

    MPC.PWPR.BIT.B0WI = 0;
    MPC.PWPR.BIT.PFSWE = 1;
    MPC.P16PFS.BYTE = 0x11;             /* P16 = USB0_VBUS (接続の検出) */
    MPC.PWPR.BIT.PFSWE = 0;
    MPC.PWPR.BIT.B0WI = 1;
    PORT1.PMR.BIT.B6 = 1;

    ICU.SLIBR185.BYTE = SLI_USB0_USBI0; /* USB0割り込みをベクタ185に割り当て */
    IR(PERIB, INTB185) = 0;
    IPR(PERIB, INTB185) = 4;            /* 時刻の割り込み (5) を先にする。許可はTinyUSBが行う */
}

/* TinyUSBが時間を測るために呼ぶ。RTOSがないときは、自分で用意する決まりになっている */
uint32_t tusb_time_millis_api(void)
{
    return board_millis();
}

void __attribute__((interrupt)) usb0_usbi0_isr(void)
{
    tud_int_handler(0);
    /* RX用のドライバは、VBUSが消えても「抜かれた」と通知しないため、ここで補う (tud_umount_cbが呼ばれる) */
    if (USB0.INTSTS0.BIT.VBSTS == 0 && tud_connected()) {
        dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, true);
    }
}

bool usb_port_powered(void)
{
    return USB0.INTSTS0.BIT.VBSTS != 0;
}

/* SYSCFGは割り込みの中でも書き換えられるため、操作の間は割り込みを止める */
void usb_port_detach(void)
{
    board_irq_disable();
    (void)tud_disconnect();
    board_irq_enable();
    if (tud_connected()) {              /* 自分で切り離したことは通知されないため、ここで補う */
        dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, false);
    }
}

void usb_port_attach(void)
{
    board_irq_disable();
    if (usb_port_powered()) {           /* 電源がなければ、来たときにTinyUSBがつなぐ */
        (void)tud_connect();
    }
    board_irq_enable();
}
