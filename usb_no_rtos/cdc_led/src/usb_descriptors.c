/* PCに送る「自己紹介」のデータ */
#include <string.h>
#include "tusb.h"

enum { ITF_CDC = 0, ITF_CDC_DATA, ITF_COUNT };
enum { STR_LANG = 0, STR_MAKER, STR_PRODUCT, STR_SERIAL, STR_CDC };

#define EP_CDC_NOTIFY 0x81      /* 最上位ビットが1 = IN (マイコン→PC) */
#define EP_CDC_OUT    0x02      /* 最上位ビットが0 = OUT (PC→マイコン) */
#define EP_CDC_IN     0x82
#define CONFIG_LEN    (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN)

static const tusb_desc_device_t s_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = TUSB_CLASS_MISC,      /* CDCは2つのインターフェースを1組で使う */
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = 0xCafe,               /* 学習用。製品には使えない */
    .idProduct          = 0x4001,
    .bcdDevice          = 0x0100,
    .iManufacturer      = STR_MAKER,
    .iProduct           = STR_PRODUCT,
    .iSerialNumber      = STR_SERIAL,
    .bNumConfigurations = 1,
};

static const uint8_t s_config[] = {
    /* 構成番号, インターフェース数, 文字列番号, 全体の長さ, 属性 (自己給電), 最大電流mA */
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_LEN, TUSB_DESC_CONFIG_ATT_SELF_POWERED, 100),
    TUD_CDC_DESCRIPTOR(ITF_CDC, STR_CDC, EP_CDC_NOTIFY, 16, EP_CDC_OUT, EP_CDC_IN, 64),
};

static const char *const s_strings[] = {
    [STR_MAKER]   = "RX65N Study",
    [STR_PRODUCT] = "RX65N CDC Echo",
    [STR_SERIAL]  = "0001",
    [STR_CDC]     = "RX65N CDC",
};

/* 以下の3つは、PCから要求されたときにTinyUSBが呼び出す */
const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&s_device;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return s_config;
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
