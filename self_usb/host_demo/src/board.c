#include "FreeRTOS.h"
#include "task.h"
#include "app_config.h"
#include "board.h"
#include "iodefine.h"

#define UART_BRR ((BOARD_PCLKB_HZ + 4UL * UART_BAUD) / (8UL * UART_BAUD) - 1UL)
_Static_assert(UART_BRR <= 255UL, "UART_BAUD is too low (30000 or more)");

/* 24MHz水晶 -> PLL x10 = 240MHz -> ICLK/PCLKA 120MHz, PCLKB/C/D・FCLK・BCLK 60MHz */
static void clock_init(void)
{
    SYSTEM.PRCR.WORD = 0xA503;             /* クロック・モジュールストップの保護解除 */

    SYSTEM.MOFCR.BYTE = 0x00;              /* 20.1-24MHz水晶用の駆動能力 */
    SYSTEM.MOSCWTCR.BYTE = 0x53;           /* 発振安定待ち 約10ms */
    SYSTEM.MOSCCR.BYTE = 0x00;
    (void)SYSTEM.MOSCCR.BYTE;
    while (SYSTEM.OSCOVFSR.BIT.MOOVF == 0) { }

    SYSTEM.PLLCR.WORD = 0x1300;            /* 1分周, x10, 入力はメインクロック */
    SYSTEM.PLLCR2.BYTE = 0x00;
    while (SYSTEM.OSCOVFSR.BIT.PLOVF == 0) { }

    SYSTEM.ROMWT.BYTE = 0x02;              /* ICLK>100MHzでは2ウェイト必須 */
    (void)SYSTEM.ROMWT.BYTE;

    SYSTEM.SCKCR.LONG = 0x21C21222;        /* BCLK/SDCLK端子出力は停止 */
    (void)SYSTEM.SCKCR.LONG;
    SYSTEM.SCKCR3.WORD = 0x0400;           /* PLLへ切り替え */
    (void)SYSTEM.SCKCR3.WORD;
}

static void gpio_init(void)
{
    PORT7.PODR.BIT.B3 = 1;                 /* 消灯にしてから出力にする */
    PORTG.PODR.BIT.B7 = 1;
    PORTG.PODR.BIT.B6 = 1;
    PORTG.PODR.BIT.B5 = 1;
    PORT7.PDR.BIT.B3 = 1;
    PORTG.PDR.BIT.B7 = 1;
    PORTG.PDR.BIT.B6 = 1;
    PORTG.PDR.BIT.B5 = 1;
    /* SW1-3 (P03/P05/P07) はリセット後の入力のまま。プルアップは基板側にある */
}

/* RTOSの1msティック。スケジューラの開始時にカーネルから呼ばれる */
void vApplicationSetupTimerInterrupt(void)
{
    SYSTEM.PRCR.WORD = 0xA502;             /* モジュールストップの保護解除 */
    MSTP(CMT0) = 0;
    SYSTEM.PRCR.WORD = 0xA500;
    CMT.CMSTR0.BIT.STR0 = 0;
    CMT0.CMCR.WORD = 0x00C0;               /* PCLKB/8, コンペアマッチ割り込み許可 */
    CMT0.CMCNT = 0;
    CMT0.CMCOR = (uint16_t)(BOARD_PCLKB_HZ / 8UL / configTICK_RATE_HZ - 1UL);
    IPR(CMT0, CMI0) = configKERNEL_INTERRUPT_PRIORITY;
    IR(CMT0, CMI0) = 0;
    IEN(CMT0, CMI0) = 1;
    CMT.CMSTR0.BIT.STR0 = 1;
}

static void uart_init(void)
{
    MSTP(SCI8) = 0;
    SCI8.SCR.BYTE = 0x00;
    SCI8.SMR.BYTE = 0x00;                  /* 調歩同期 8N1, PCLKB/1 */
    SCI8.SCMR.BYTE = 0xF2;
    SCI8.SEMR.BYTE = 0x50;                 /* BGDM=1, ABCS=1: 1ビット = 8 x (BRR+1) クロック */
    SCI8.BRR = (uint8_t)UART_BRR;

    PORTJ.PODR.BIT.B2 = 1;
    PORTJ.PDR.BIT.B2 = 1;
    MPC.PWPR.BIT.B0WI = 0;
    MPC.PWPR.BIT.PFSWE = 1;
    MPC.PJ1PFS.BYTE = 0x0A;                /* RXD8 */
    MPC.PJ2PFS.BYTE = 0x0A;                /* TXD8 */
    MPC.PWPR.BIT.PFSWE = 0;
    MPC.PWPR.BIT.B0WI = 1;
    PORTJ.PMR.BIT.B1 = 1;
    PORTJ.PMR.BIT.B2 = 1;

    SCI8.SCR.BYTE = 0x20;                  /* 送信のみ許可 */
}

void board_init(void)
{
    clock_init();
    gpio_init();
    uart_init();
    SYSTEM.PRCR.WORD = 0xA500;
}

/* 複数のタスクから呼べるよう、端子の読み書きの間は切り替えを禁止する */
static void led_update(uint8_t mask, uint8_t on)
{
    taskENTER_CRITICAL();
    if (mask & LED0) { PORT7.PODR.BIT.B3 = (on & LED0) ? 0 : 1; }
    if (mask & LED1) { PORTG.PODR.BIT.B7 = (on & LED1) ? 0 : 1; }
    if (mask & LED2) { PORTG.PODR.BIT.B6 = (on & LED2) ? 0 : 1; }
    if (mask & LED3) { PORTG.PODR.BIT.B5 = (on & LED3) ? 0 : 1; }
    taskEXIT_CRITICAL();
}

void board_led_on(uint8_t mask)
{
    led_update(mask, LED_ALL);
}

void board_led_off(uint8_t mask)
{
    led_update(mask, 0);
}

void board_led_write(uint8_t mask)
{
    led_update(LED_ALL, mask);
}

void board_led_toggle(uint8_t mask)
{
    taskENTER_CRITICAL();
    led_update(mask, (uint8_t)~board_led_state());
    taskEXIT_CRITICAL();
}

/* 出力の設定値から求めた点灯状態 */
uint8_t board_led_state(void)
{
    return (uint8_t)((PORT7.PODR.BIT.B3 ? 0u : LED0) | (PORTG.PODR.BIT.B7 ? 0u : LED1) |
                     (PORTG.PODR.BIT.B6 ? 0u : LED2) | (PORTG.PODR.BIT.B5 ? 0u : LED3));
}

uint8_t board_sw_read(void)
{
    return (uint8_t)((PORT0.PIDR.BIT.B3 ? 0u : SW1_MASK) | (PORT0.PIDR.BIT.B5 ? 0u : SW2_MASK) |
                     (PORT0.PIDR.BIT.B7 ? 0u : SW3_MASK));
}

static void __attribute__((noinline)) uart_putc(uint8_t c)
{
    while (SCI8.SSR.BIT.TDRE == 0) { }
    SCI8.TDR = c;
}

void board_uart_puts(const char *s)
{
    while (*s != '\0') {
        uart_putc((uint8_t)*s++);
    }
}
