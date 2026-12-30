/* RX65NのUSB0とTinyUSBをつなぐ部分 (クロック、端子、割り込み、USB0_1の5V)
 *
 * J16を2-3にすると、P16は電源スイッチIC (MIC2025-1) のENにつながる。Highで5Vが出る。
 * 電流が多すぎるとICのFLGがLowになり、P14で分かる。
 */
#include "board.h"
#include "iodefine.h"
#include "tusb.h"
#include "host/hcd.h"
#include "usb_port.h"

#define SLI_USB0_USBI0  62      /* USB0割り込みの要因番号 */
#define HUB_ADDR        (CFG_TUH_DEVICE_MAX + 1)    /* TinyUSBは、ハブに機器の次のアドレスを割り当てる */
#define INTSTS1_EOFERR  0x0040  /* 通信の異常を検出した */

bool usb_port_init(void)
{
    /* J16が1-2 (デバイス用) でUSB0_2がPCにつながっていると、P16はHighになる。2-3なら基板の抵抗でLow */
    if (PORT1.PIDR.BIT.B6 != 0) {
        return false;
    }

    SYSTEM.PRCR.WORD = 0xA503;          /* クロック・モジュールストップの保護解除 */
    SYSTEM.SCKCR2.WORD = 0x0041;        /* USBクロック = PLL 240MHz / 5 = 48MHz */
    (void)SYSTEM.SCKCR2.WORD;
    MSTP(USB0) = 0;                     /* USB0に動作クロックを供給 */
    (void)MSTP(USB0);
    SYSTEM.PRCR.WORD = 0xA500;

    /* 過電流のときに自分で止めるため、P16とP14は普通のポートとして使う。P14はリセット後の入力のまま */
    PORT1.PODR.BIT.B6 = 0;
    PORT1.PDR.BIT.B6 = 1;

    ICU.SLIBR185.BYTE = SLI_USB0_USBI0; /* USB0割り込みをベクタ185に割り当て */
    IR(PERIB, INTB185) = 0;
    IPR(PERIB, INTB185) = 4;            /* 時刻の割り込み (5) を先にする。許可はTinyUSBが行う */
    return true;
}

void usb_port_vbus(bool on)
{
    PORT1.PODR.BIT.B6 = on ? 1 : 0;
}

bool usb_port_overcurrent(void)
{
    return PORT1.PIDR.BIT.B4 == 0;
}

/* ロースピードの機器 (多くのキーボード) と通信するときは、専用の設定が要る。TinyUSBは行わないため、ここで補う。
 * ハブの先にロースピードの機器があるときも要る。ないと、通信の異常でハブの先やバス全体が止まることがある。
 * 速度は接続直後のリセットで決まり、最初の通信はその約50ms後なので、5msごとの確認で間に合う */
bool usb_port_poll(void)
{
    USB0.SOFCFG.BIT.TRNENSEL = (hcd_port_speed_get(0) == TUSB_SPEED_LOW || tuh_connected(HUB_ADDR)) ? 1 : 0;

    /* バスのリセット中に機器が抜けると、TinyUSBはリセットを出したままにする。次の接続を検出できないので、ここで終える。
     * ATTCHE=1は、機器がつながっていないことを表す */
    if (USB0.INTENB1.BIT.ATTCHE != 0 && USB0.DVSTCTR0.BIT.USBRST != 0) {
        hcd_port_reset_end(0);
    }

    /* 機器がつながっている間はATTCHE=0、UACT=1。通信の異常 (EOFERR) が起きると、USB回路はUACTを0にして
     * バスを止める。TinyUSBはこれを見ていないため、抜けたことにして、次の接続を待たせる */
    if (USB0.INTENB1.BIT.ATTCHE != 0 || USB0.DVSTCTR0.BIT.UACT != 0) {
        return false;
    }
    if (USB0.DCPCTR.BIT.SUREQ != 0) {
        USB0.DCPCTR.BIT.SUREQCLR = 1;
    }
    USB0.INTSTS1.WORD = (uint16_t)~INTSTS1_EOFERR;      /* 0を書いたビットだけが消える */
    hcd_event_device_remove(0, false);
    board_irq_disable();
    USB0.INTENB1.BIT.DTCHE = 0;
    USB0.INTENB1.BIT.ATTCHE = 1;
    board_irq_enable();
    return true;
}

/* TinyUSBが時間を測るために呼ぶ。RTOSがないときは、自分で用意する決まりになっている */
uint32_t tusb_time_millis_api(void)
{
    return board_millis();
}

void __attribute__((interrupt)) usb0_usbi0_isr(void)
{
    tuh_int_handler(0);
}
