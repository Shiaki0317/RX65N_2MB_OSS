/* TinyUSBの設定。ファイル名はTinyUSBが決めている */
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_MCU            OPT_MCU_RX65X       /* マイコンの種類 */
#define CFG_TUSB_OS             OPT_OS_FREERTOS     /* templateのFreeRTOS上で動かす */
#define CFG_TUSB_DEBUG          0

#define CFG_TUH_ENABLED         1                   /* ホスト機能を使う */
#define CFG_TUH_MAX_SPEED       OPT_MODE_FULL_SPEED
#define CFG_TUH_DEVICE_MAX      2                   /* 同時に使える機器は2台。ハブは数えない */
#define CFG_TUH_HUB             1                   /* 使えるハブは1台。ハブの先にハブはつなげない */
#define CFG_TUH_ENUMERATION_BUFSIZE 1024            /* 機器の自己紹介を受け取る場所。機能の多い機器ほど長い (Webカメラの例: 561バイト) */

#define CFG_TUH_CONTROL_TIMEOUT_MS  1000            /* 応答しない機器を待つ時間。待つ間は、次の機器を認識できない */

#define CFG_TUH_HID             4                   /* キーボード。1台で複数のインターフェースを持つものがある */
#define CFG_TUH_MSC             1                   /* USBメモリ */

#endif
