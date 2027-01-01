/* キーボード (HID)。情報は1つずつ送り、PCが受け取るまで次を送らない */
#include <string.h>
#include "usb_hid.h"
#include "usb_hw.h"
#include "usb_os.h"

#define REQ_GET_REPORT      0x01u
#define REQ_GET_IDLE        0x02u
#define REQ_GET_PROTOCOL    0x03u
#define REQ_SET_REPORT      0x09u
#define REQ_SET_IDLE        0x0Au
#define REQ_SET_PROTOCOL    0x0Bu

/* 形を「種類と値」の並びで書く。PCはこれを読んで、届く8バイトの意味を知る */
const uint8_t usb_hid_keyboard_report[USB_HID_KEYBOARD_REPORT_LENGTH] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,     /* キーボードの始まり */
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,     /* 修飾キー8個 (左Ctrlから右GUI) */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,     /* 1ビットずつ */
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,     /* 予約の1バイト */
    0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x95, 0x05, 0x75, 0x01, 0x91, 0x02,     /* PCから: ランプ5個 */
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,     /* PCから: 余りの3ビット */
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x15, 0x00, 0x25, 0x65,     /* キーの番号0-101 */
    0x95, 0x06, 0x75, 0x08, 0x81, 0x00,     /* 1バイトずつ6個 */
    0xC0,                                   /* 終わり */
};

static volatile bool s_configured;
static volatile bool s_busy;            /* 送った情報を、PCがまだ受け取っていない */
static uint8_t s_report[USB_HID_REPORT_MAX];    /* 最後に送った情報 */
static uint8_t s_idle;
static uint8_t s_protocol;              /* 0=起動時の簡単な形, 1=レポート記述子の形。キーボードではどちらも同じ */
static uint8_t s_leds, s_leds_new;

static void on_configured(bool configured)
{
    s_busy = false;
    s_protocol = 1;
    s_leds = 0;
    memset(s_report, 0, sizeof(s_report));
    s_configured = configured;
}

static bool on_setup(const usb_setup_t *setup)
{
    if (setup->bmRequestType == (USB_DIR_IN | USB_REQ_TYPE_STANDARD | USB_RECIPIENT_INTERFACE)) {
        if (setup->bRequest != USB_REQ_GET_DESCRIPTOR || setup->wValue >> 8 != USB_DESC_HID_REPORT) {
            return false;
        }
        usb_device_reply(setup, usb_hid_keyboard_report, sizeof(usb_hid_keyboard_report));
        return true;
    }
    if ((setup->bmRequestType & USB_REQ_TYPE_MASK) != USB_REQ_TYPE_CLASS) {
        return false;
    }
    switch (setup->bRequest) {
    case REQ_GET_REPORT:
        usb_device_reply(setup, s_report, sizeof(s_report));
        return true;
    case REQ_SET_REPORT:
        if (setup->wLength != sizeof(s_leds_new)) {
            return false;
        }
        usb_device_receive(&s_leds_new, sizeof(s_leds_new));
        return true;
    case REQ_GET_IDLE:
        usb_device_reply(setup, &s_idle, 1);
        return true;
    case REQ_SET_IDLE:                      /* 変化がなくても送り直す間隔。0 (変化したときだけ) として扱う */
        s_idle = (uint8_t)(setup->wValue >> 8);
        usb_device_ack();
        return true;
    case REQ_GET_PROTOCOL:
        usb_device_reply(setup, &s_protocol, 1);
        return true;
    case REQ_SET_PROTOCOL:
        s_protocol = (uint8_t)setup->wValue;
        usb_device_ack();
        return true;
    default:
        return false;
    }
}

static bool on_ep0_received(const usb_setup_t *setup)
{
    if (setup->bRequest != REQ_SET_REPORT) {
        return false;
    }
    s_leds = s_leds_new;
    return true;
}

/* PCが受け取り、回路に空きができた */
static void on_endpoint(uint8_t ep)
{
    if (ep == USB_HID_EP_IN) {
        s_busy = false;
    }
}

const usb_class_t usb_hid_class = {
    .on_configured   = on_configured,
    .on_setup        = on_setup,
    .on_ep0_received = on_ep0_received,
    .on_endpoint     = on_endpoint,
};

/* ---- アプリから呼ぶ ---- */

bool usb_hid_ready(void)
{
    return s_configured && !s_busy;
}

bool usb_hid_send(const void *report, size_t len)
{
    uint32_t key = usb_os_lock();
    bool ok = usb_hid_ready() && len <= sizeof(s_report) && usb_hw_ep_write(USB_HID_EP_IN, report, len);

    if (ok) {
        s_busy = true;
        memcpy(s_report, report, len);
    }
    usb_os_unlock(key);
    return ok;
}

uint8_t usb_hid_leds(void)
{
    return s_leds;
}
