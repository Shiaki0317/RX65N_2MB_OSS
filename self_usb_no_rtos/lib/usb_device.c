/* USBデバイスに共通の処理。レジスタにもRTOSにも触らないので、PCの上でも試験できる (tests/host_test.c) */
#include "usb_device.h"
#include "usb_hw.h"
#include "usb_os.h"

#define STRING_MAX      31u
#define ALL_INTERFACES  (-1)

static const usb_descriptors_t *s_desc;
static const usb_class_t       *s_class;
static usb_setup_t      s_setup;            /* 処理中の要求 */
static volatile bool    s_attached;
static volatile bool    s_suspended;
static bool             s_remote_wakeup;    /* PCが、休止から起こすことを許した */
static volatile uint8_t s_configuration;    /* PCが選んだ構成の番号。0は未認識 */

static uint16_t config_length(void)
{
    return (uint16_t)(s_desc->configuration[2] | s_desc->configuration[3] << 8);
}

/* 構成記述子をたどり、指定したインターフェースのエンドポイントを開く */
static bool open_endpoints(int interface)
{
    const uint8_t *p = s_desc->configuration;
    const uint8_t *end = p + config_length();
    int current = ALL_INTERFACES;

    for (; p < end && p[0] != 0; p += p[0]) {
        if (p[1] == USB_DESC_INTERFACE) {
            current = p[2];
        } else if (p[1] == USB_DESC_ENDPOINT && (interface == ALL_INTERFACES || interface == current)) {
            if (!usb_hw_ep_open(p[2], p[3] & 3u, (uint16_t)(p[4] | p[5] << 8))) {
                return false;
            }
        }
    }
    return true;
}

static void unconfigure(void)
{
    usb_hw_ep_close_all();
    if (s_configuration != 0) {
        s_configuration = 0;
        s_class->on_configured(false);
    }
}

/* ---- 返事 ---- */

void usb_device_reply(const usb_setup_t *setup, const void *data, size_t len)
{
    /* 求めより短い返事が64の倍数で終わるときは、長さ0のパケットで「ここまで」と伝える */
    bool zlp = len < setup->wLength && len % USB_EP0_SIZE == 0;

    usb_hw_ep0_send(data, len < setup->wLength ? len : setup->wLength, zlp);
}

void usb_device_receive(void *buf, size_t len)
{
    usb_hw_ep0_receive(buf, len);
}

void usb_device_ack(void)
{
    usb_hw_ep0_ack();
}

/* ---- 標準要求 ---- */

static bool reply_string(const usb_setup_t *setup, uint8_t index)
{
    static uint8_t buf[2 + 2 * STRING_MAX];
    size_t n = 0;

    if (index == 0) {
        buf[2] = 0x09;                      /* 0番は言語の一覧。0x0409 = 英語 (米国) */
        buf[3] = 0x04;
        n = 1;
    } else if (index < s_desc->string_count && s_desc->strings[index] != NULL) {
        for (const char *s = s_desc->strings[index]; s[n] != '\0' && n < STRING_MAX; n++) {
            buf[2 + 2 * n] = (uint8_t)s[n];
            buf[3 + 2 * n] = 0;
        }
    } else {
        return false;
    }
    buf[0] = (uint8_t)(2 + 2 * n);
    buf[1] = USB_DESC_STRING;
    usb_device_reply(setup, buf, buf[0]);
    return true;
}

static bool get_descriptor(const usb_setup_t *setup)
{
    uint8_t index = (uint8_t)setup->wValue;

    switch (setup->wValue >> 8) {
    case USB_DESC_DEVICE:
        usb_device_reply(setup, s_desc->device, s_desc->device[0]);
        return true;
    case USB_DESC_CONFIGURATION:
        if (index != 0) {
            return false;
        }
        usb_device_reply(setup, s_desc->configuration, config_length());
        return true;
    case USB_DESC_STRING:
        return reply_string(setup, index);
    default:
        return false;                       /* ハイスピード用の問い合わせなど */
    }
}

static bool set_configuration(uint8_t value)
{
    if (value != 0 && value != s_desc->configuration[5]) {
        return false;
    }
    unconfigure();
    if (value != 0) {
        if (!open_endpoints(ALL_INTERFACES)) {
            usb_hw_ep_close_all();
            return false;
        }
        s_configuration = value;
        s_class->on_configured(true);
    }
    usb_hw_ep0_ack();
    usb_os_notify(USB_EVENT_STATE);
    return true;
}

static bool device_request(const usb_setup_t *setup)
{
    static uint8_t reply[2];

    switch (setup->bRequest) {
    case USB_REQ_GET_STATUS:
        reply[0] = (uint8_t)(((s_desc->configuration[7] & USB_ATTR_SELF_POWERED) ? 1u : 0u) |
                             (s_remote_wakeup ? 2u : 0u));
        reply[1] = 0;
        usb_device_reply(setup, reply, 2);
        return true;
    case USB_REQ_SET_FEATURE:
    case USB_REQ_CLEAR_FEATURE:
        if (setup->wValue != USB_FEATURE_REMOTE_WAKEUP ||
            !(s_desc->configuration[7] & USB_ATTR_REMOTE_WAKEUP)) {
            return false;
        }
        s_remote_wakeup = setup->bRequest == USB_REQ_SET_FEATURE;
        usb_hw_ep0_ack();
        return true;
    case USB_REQ_GET_DESCRIPTOR:
        return get_descriptor(setup);
    case USB_REQ_GET_CONFIGURATION:
        reply[0] = s_configuration;
        usb_device_reply(setup, reply, 1);
        return true;
    case USB_REQ_SET_CONFIGURATION:
        return set_configuration((uint8_t)setup->wValue);
    default:
        return false;                       /* SET_ADDRESSは回路が答える */
    }
}

static bool interface_request(const usb_setup_t *setup)
{
    static uint8_t reply[2];
    uint8_t interface = (uint8_t)setup->wIndex;

    if (s_configuration == 0 || interface >= s_desc->configuration[4]) {
        return false;
    }
    switch (setup->bRequest) {
    case USB_REQ_GET_STATUS:
        usb_device_reply(setup, reply, 2);
        return true;
    case USB_REQ_GET_INTERFACE:
        usb_device_reply(setup, reply, 1);  /* 代替設定は0番だけ */
        return true;
    case USB_REQ_SET_INTERFACE:
        if (setup->wValue != 0 || !open_endpoints(interface)) {
            return false;
        }
        usb_hw_ep0_ack();
        return true;
    default:
        return s_class->on_setup(setup);    /* 種類ごとの記述子など */
    }
}

static bool endpoint_request(const usb_setup_t *setup)
{
    static uint8_t reply[2];
    uint8_t ep = (uint8_t)setup->wIndex;
    bool is_ep0 = (ep & 0x0F) == 0;

    if (!is_ep0 && !usb_hw_ep_is_open(ep)) {
        return false;
    }
    switch (setup->bRequest) {
    case USB_REQ_GET_STATUS:
        reply[0] = !is_ep0 && usb_hw_ep_is_stalled(ep);
        reply[1] = 0;
        usb_device_reply(setup, reply, 2);
        return true;
    case USB_REQ_SET_FEATURE:
        if (setup->wValue != USB_FEATURE_ENDPOINT_HALT || is_ep0) {
            return false;
        }
        usb_hw_ep_stall(ep);
        usb_hw_ep0_ack();
        return true;
    case USB_REQ_CLEAR_FEATURE:
        if (setup->wValue != USB_FEATURE_ENDPOINT_HALT) {
            return false;
        }
        if (!is_ep0) {
            usb_hw_ep_clear_stall(ep);
            s_class->on_endpoint(ep);       /* 止まっていた送受信を再開する */
        }
        usb_hw_ep0_ack();
        return true;
    default:
        return false;
    }
}

/* ---- usb_hw.cの割り込みから呼ばれる ---- */

void usb_device_on_setup(const usb_setup_t *setup)
{
    bool ok = false;

    s_setup = *setup;
    switch (setup->bmRequestType & USB_REQ_TYPE_MASK) {
    case USB_REQ_TYPE_STANDARD:
        switch (setup->bmRequestType & USB_REQ_RECIPIENT_MASK) {
        case USB_RECIPIENT_DEVICE:    ok = device_request(setup); break;
        case USB_RECIPIENT_INTERFACE: ok = interface_request(setup); break;
        case USB_RECIPIENT_ENDPOINT:  ok = endpoint_request(setup); break;
        default: break;
        }
        break;
    case USB_REQ_TYPE_CLASS:
        ok = s_configuration != 0 && s_class->on_setup(setup);
        break;
    default:
        break;
    }
    if (!ok) {
        usb_hw_ep0_stall();
    }
}

bool usb_device_on_ep0_received(void)
{
    return s_class->on_ep0_received(&s_setup);
}

void usb_device_on_endpoint(uint8_t ep)
{
    if (s_configuration != 0) {
        s_class->on_endpoint(ep);
    }
}

void usb_device_on_reset(void)
{
    s_suspended = false;
    s_remote_wakeup = false;                /* 許可は、接続をやり直すと消える */
    unconfigure();
    usb_os_notify(USB_EVENT_STATE);
}

void usb_device_on_suspend(bool suspended)
{
    s_suspended = suspended;
    usb_os_notify(USB_EVENT_STATE);
}

void usb_device_on_vbus(bool present)
{
    s_attached = present;
    s_suspended = false;
    s_remote_wakeup = false;
    if (!present) {
        unconfigure();
    }
    usb_os_notify(USB_EVENT_STATE);
}

/* ---- アプリから呼ぶ ---- */

bool usb_device_init(const usb_descriptors_t *descriptors, const usb_class_t *class_driver)
{
    s_desc = descriptors;
    s_class = class_driver;
    usb_os_init();
    return usb_hw_init();
}

usb_state_t usb_device_state(void)
{
    if (!s_attached) {
        return USB_DETACHED;
    }
    if (s_configuration == 0) {
        return USB_ATTACHED;
    }
    return s_suspended ? USB_SUSPENDED : USB_CONFIGURED;
}

void usb_device_attach(bool attach)
{
    uint32_t key = usb_os_lock();

    usb_hw_attach(attach);
    usb_os_unlock(key);
}

bool usb_device_wakeup(void)
{
    uint32_t key = usb_os_lock();
    bool ok = s_suspended && s_remote_wakeup;

    if (ok) {
        usb_hw_wakeup();
    }
    usb_os_unlock(key);
    return ok;
}
