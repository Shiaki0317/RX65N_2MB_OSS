/* PCに送る「自己紹介」のデータ */
#include "app_config.h"
#include "usb_descriptors.h"
#include "usb_msc.h"

enum { STR_LANG = 0, STR_MAKER, STR_PRODUCT, STR_SERIAL, STR_DISK, STR_COUNT };

#define CONFIG_LENGTH (9 + USB_MSC_DESC_LENGTH)

static const uint8_t s_device[] = {
    18, USB_DESC_DEVICE,
    USB_U16(0x0200),                /* USB 2.0 */
    0, 0, 0,                        /* 種類はインターフェースごとに示す */
    USB_EP0_SIZE,
    USB_U16(0xCAFE),                /* ベンダーID。学習用。製品には使えない */
    USB_U16(USB_PRODUCT_ID),
    USB_U16(0x0100),                /* 機器の版 1.00 */
    STR_MAKER, STR_PRODUCT, STR_SERIAL,
    1,                              /* 構成の数 */
};
_Static_assert(sizeof(s_device) == 18, "device descriptor must be 18 bytes");

static const uint8_t s_configuration[] = {
    9, USB_DESC_CONFIGURATION, USB_U16(CONFIG_LENGTH),
    1,                              /* インターフェースの数 */
    1,                              /* 構成の番号 */
    0,                              /* 構成の名前: なし */
    USB_ATTR_ALWAYS | USB_ATTR_SELF_POWERED,
    100 / 2,                        /* 最大電流 100mA (2mA単位) */
    USB_MSC_DESCRIPTOR(0, STR_DISK),
};
_Static_assert(sizeof(s_configuration) == CONFIG_LENGTH, "CONFIG_LENGTH is wrong");

static const char *const s_strings[STR_COUNT] = {
    [STR_MAKER]   = "RX65N Study",
    [STR_PRODUCT] = USB_PRODUCT_NAME,
    [STR_SERIAL]  = "000000004016",       /* USBメモリでは、12文字以上の16進数と決まっている */
    [STR_DISK]    = "RX65N RAM Disk",
};

const usb_descriptors_t usb_descriptors = {
    .device        = s_device,
    .configuration = s_configuration,
    .strings       = s_strings,
    .string_count  = STR_COUNT,
};
