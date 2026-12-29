/* TinyUSBの設定。ファイル名はTinyUSBが決めている */
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_MCU            OPT_MCU_RX65X       /* マイコンの種類 */
#define CFG_TUSB_OS             OPT_OS_FREERTOS     /* templateのFreeRTOS上で動かす */
#define CFG_TUSB_DEBUG          0

#define CFG_TUD_ENABLED         1                   /* デバイス機能を使う */
#define CFG_TUD_MAX_SPEED       OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE  64

#define CFG_TUD_CDC             1                   /* 仮想シリアルポートを1つ */
#define CFG_TUD_CDC_RX_BUFSIZE  256
#define CFG_TUD_CDC_TX_BUFSIZE  256

#endif
