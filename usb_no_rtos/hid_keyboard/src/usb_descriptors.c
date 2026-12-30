/* PCに送る「自己紹介」のデータ */
#include <string.h>
#include "tusb.h"

enum { ITF_HID = 0, ITF_COUNT };
enum { STR_LANG = 0, STR_MAKER, STR_PRODUCT, STR_SERIAL, STR_HID };

#define EP_HID_IN     0x81      /* 最上位ビットが1 = IN (マイコン→PC) */
#define HID_POLL_MS   10        /* PCが聞きに来る間隔 */
#define CONFIG_LEN    (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)

static const tusb_desc_device_t s_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = 0,                    /* 種類はインターフェースごとに示す */
    .bDeviceSubClass    = 0,
    .bDeviceProtocol    = 0,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = 0xCafe,               /* 学習用。製品には使えない */
    .idProduct          = 0x4002,               /* cdc_echoとは別の番号にする */
    .bcdDevice          = 0x0100,
    .iManufacturer      = STR_MAKER,
    .iProduct           = STR_PRODUCT,
    .iSerialNumber      = STR_SERIAL,
    .bNumConfigurations = 1,
};

/* レポート記述子: 送るデータの形。修飾キー1バイト、予約1バイト、押しているキー6個 */
static const uint8_t s_report[] = { TUD_HID_REPORT_DESC_KEYBOARD() };

static const uint8_t s_config[] = {
    /* 構成番号, インターフェース数, 文字列番号, 全体の長さ, 属性 (自己給電), 最大電流mA */
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_LEN, TUSB_DESC_CONFIG_ATT_SELF_POWERED, 100),
    TUD_HID_DESCRIPTOR(ITF_HID, STR_HID, HID_ITF_PROTOCOL_KEYBOARD, sizeof(s_report), EP_HID_IN,
                       CFG_TUD_HID_EP_BUFSIZE, HID_POLL_MS),
};

static const char *const s_strings[] = {
    [STR_MAKER]   = "RX65N Study",
    [STR_PRODUCT] = "RX65N Keyboard",
    [STR_SERIAL]  = "0001",
    [STR_HID]     = "RX65N HID",
};

/* 以下の4つは、PCから要求されたときにTinyUSBが呼び出す */
const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&s_device;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return s_config;
}

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return s_report;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    static uint16_t buf[32];
    size_t len;

    (void)langid;
    if (index == STR_LANG) {
        buf[1] = 0x0409;                        /* 英語 (米国) */
        len = 1;
    } else if (index < TU_ARRAY_SIZE(s_strings)) {
        len = strlen(s_strings[index]);
        if (len > TU_ARRAY_SIZE(buf) - 1) {
            len = TU_ARRAY_SIZE(buf) - 1;
        }
        for (size_t i = 0; i < len; i++) {
            buf[1 + i] = (uint8_t)s_strings[index][i];
        }
    } else {
        return NULL;
    }
    buf[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return buf;
}
