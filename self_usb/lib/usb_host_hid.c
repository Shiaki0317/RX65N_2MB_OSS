/* USBキーボード (ホスト側)。起動時用の簡単な形 (ブートプロトコル) を使うので、レポート記述子は読まない */
#include "usb_host_hid.h"

#define TO_INTERFACE        (USB_REQ_TYPE_CLASS | USB_RECIPIENT_INTERFACE)
#define REQ_SET_IDLE        0x0Au
#define REQ_SET_PROTOCOL    0x0Bu
#define RETRY_MS            10u

typedef struct {
    co_t     co;
    usb_transfer_t t, control;
    bool     used;
    uint8_t  interface;
    uint8_t  ep;
    uint8_t  pipe;
    uint8_t  size;
    uint32_t start_ms;
    union {                             /* 回路から読む場所。中身は、押しているキーの番号 */
        uint8_t raw[64];
        usb_hid_keyboard_t keys;
    } report;
} keyboard_t;

static keyboard_t s_keyboard[USB_HOST_DEVICE_MAX + 1];

static bool hid_open(uint8_t addr, const uint8_t *config, size_t len)
{
    keyboard_t *k = &s_keyboard[addr];
    const uint8_t *interface = usb_host_find_interface(config, len, 0x03, 0x01, 0x01);  /* HID、ブート、キーボード */
    const uint8_t *ep = interface ? usb_host_find_endpoint(config, len, interface, USB_EP_INTERRUPT, USB_DIR_IN) : NULL;

    *k = (keyboard_t){ 0 };
    if (ep == NULL || (k->pipe = usb_host_open_endpoint(addr, ep)) == 0) {
        return false;
    }
    k->used = true;
    k->interface = interface[2];
    k->ep = ep[2];
    k->size = ep[4];
    return true;
}

static bool run(uint8_t addr)
{
    keyboard_t *k = &s_keyboard[addr];
    co_t *co = &k->co;

    CO_BEGIN(co);
    /* どちらも、対応していない機器がある。失敗しても進む */
    USB_HOST_REQUEST(co, &k->control, addr, TO_INTERFACE, REQ_SET_PROTOCOL, 0, k->interface, 0, NULL);
    USB_HOST_REQUEST(co, &k->control, addr, TO_INTERFACE, REQ_SET_IDLE, 0, k->interface, 0, NULL);
    usb_host_app->on_keyboard(addr);

    for (;;) {
        /* 変化がない間、機器は「待って」と答え続けるので、時間切れはない */
        usb_host_transfer(&k->t, k->pipe, k->report.raw, k->size);
        CO_WAIT(co, k->t.result != USB_BUSY);
        if (k->t.result == USB_OK) {
            if (k->t.len >= sizeof(k->report.keys)) {
                usb_host_app->on_keys(addr, &k->report.keys);
            }
            continue;
        }
        if (k->t.result == USB_STALL) {
            USB_HOST_REQUEST(co, &k->control, addr, USB_RECIPIENT_ENDPOINT, USB_REQ_CLEAR_FEATURE,
                             USB_FEATURE_ENDPOINT_HALT, k->ep, 0, NULL);
            usb_host_clear_toggle(k->pipe);
        }
        k->start_ms = usb_host_now();
        CO_WAIT(co, usb_host_now() - k->start_ms >= RETRY_MS);
    }
    CO_END(co);
}

static void hid_poll(uint8_t addr)
{
    if (s_keyboard[addr].used) {
        (void)run(addr);
    }
}

static void hid_close(uint8_t addr)
{
    if (addr <= USB_HOST_DEVICE_MAX) {
        s_keyboard[addr].used = false;
    }
}

const usb_host_class_t usb_host_hid_class = { .open = hid_open, .poll = hid_poll, .close = hid_close };

char usb_host_key_char(uint8_t key, bool shift)
{
    /* キーの番号0x1Eから順に並べる。Enter (0x28)、BackSpace (0x2A) なども同じ並びの中にある */
    static const char normal[] = "1234567890\r\033\b\t -=[]\\#;'`,./";
    static const char shifted[] = "!@#$%^&*()\r\033\b\t _+{}|~:\"~<>?";
    static const char keypad[] = "/*-+\r1234567890.";            /* 0x54から */

    if (key >= 0x04 && key <= 0x1D) {
        return (char)((shift ? 'A' : 'a') + key - 0x04);
    }
    if (key >= 0x1E && key < 0x1E + sizeof(normal) - 1) {
        return (shift ? shifted : normal)[key - 0x1E];
    }
    if (key >= 0x54 && key < 0x54 + sizeof(keypad) - 1) {
        return keypad[key - 0x54];
    }
    return '\0';
}
