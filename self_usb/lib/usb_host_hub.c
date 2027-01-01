/* USBハブ。1台だけで、ハブの先のハブには対応しない */
#include "usb_host.h"

#define HUB                 USB_HOST_HUB_ADDRESS
#define TO_HUB              (USB_REQ_TYPE_CLASS | USB_RECIPIENT_DEVICE)
#define TO_PORT             (USB_REQ_TYPE_CLASS | 3u)
#define DESC_HUB            0x29u
#define PORT_MAX            7u          /* 変化の知らせが1バイトに収まる数 */

/* 口 (ポート) の機能の番号。SET_FEATUREとCLEAR_FEATUREで使う */
#define PORT_ENABLE         1u
#define PORT_RESET          4u
#define PORT_POWER          8u
#define PORT_CHANGE         16u         /* ここから5つは、変化の印を消す */
#define PORT_CHANGE_COUNT   5u

/* 口の状態 (wPortStatus) と、変化の印 (wPortChange) */
#define STATUS_CONNECTED    0x0001u
#define STATUS_ENABLED      0x0002u
#define STATUS_LOW_SPEED    0x0200u
#define CHANGE_CONNECTION   0x0001u
#define CHANGE_RESET        0x0010u

#define DEBOUNCE_MS         100u
#define RESET_TIMEOUT_MS    500u
#define RECOVERY_MS         20u
#define RETRY_MS            100u
#define TRIES               3u

static struct {
    co_t     co, port_co, status_co;
    usb_transfer_t t, change_t;
    uint8_t  ep;
    uint8_t  pipe;
    uint8_t  ports;
    uint8_t  port;                      /* 調べている口。1から */
    uint8_t  changed;                   /* 変化のあった口。ビットの番号が口の番号 */
    uint8_t  buf[16];
    uint8_t  change_buf[64];
    uint8_t  size;
    uint16_t status, change;
    unsigned bit, tries, power_ms;
    bool     full;                      /* 台数を超えていた */
    uint32_t start_ms;
} s_hub;

void usb_host_hub_open(const uint8_t *config, size_t len)
{
    const uint8_t *interface = usb_host_find_interface(config, len, 0x09, 0, 0);
    const uint8_t *ep = interface ? usb_host_find_endpoint(config, len, interface, USB_EP_INTERRUPT, USB_DIR_IN) : NULL;

    s_hub.co.line = s_hub.port_co.line = s_hub.status_co.line = 0;
    s_hub.pipe = ep ? usb_host_open_endpoint(HUB, ep) : 0;
    s_hub.size = ep ? ep[4] : 0;
    s_hub.ep = ep ? ep[2] : 0;
}

static bool waited(uint32_t ms)
{
    return usb_host_now() - s_hub.start_ms >= ms;
}

/* 口の状態を読み、変化の印を消す。先に消すので、この後の変化は、また知らせが来る。読めなければ、どちらも0 */
static bool read_status(void)
{
    co_t *co = &s_hub.status_co;
    usb_transfer_t *t = &s_hub.t;

    CO_BEGIN(co);
    s_hub.status = s_hub.change = 0;
    USB_HOST_REQUEST(co, t, HUB, USB_DIR_IN | TO_PORT, USB_REQ_GET_STATUS, 0, s_hub.port, 4, s_hub.buf);
    if (t->result != USB_OK || t->len < 4) {
        CO_RETURN(co);
    }
    s_hub.status = (uint16_t)(s_hub.buf[0] | s_hub.buf[1] << 8);
    s_hub.change = (uint16_t)(s_hub.buf[2] | s_hub.buf[3] << 8);
    for (s_hub.bit = 0; s_hub.bit < PORT_CHANGE_COUNT; s_hub.bit++) {
        if (s_hub.change >> s_hub.bit & 1u) {
            USB_HOST_REQUEST(co, t, HUB, TO_PORT, USB_REQ_CLEAR_FEATURE, (uint16_t)(PORT_CHANGE + s_hub.bit), s_hub.port,
                             0, NULL);
        }
    }
    CO_END(co);
}

/* 1つの口の変化を調べ、外れていれば片付け、つながっていれば認識する */
static bool port_run(void)
{
    co_t *co = &s_hub.port_co;
    usb_transfer_t *t = &s_hub.t;

    CO_BEGIN(co);
    CO_WAIT(co, read_status());
    if ((s_hub.change & CHANGE_CONNECTION) || !(s_hub.status & STATUS_ENABLED)) {
        usb_host_remove(usb_host_device_at(s_hub.port));
    }
    if (usb_host_device_at(s_hub.port) != 0) {
        CO_RETURN(co);                  /* 変わらず使えている */
    }

    /* 落ち着くまで待つ。つながった直後に、自分で一度切れる機器もある */
    while ((s_hub.status & STATUS_CONNECTED)) {
        s_hub.start_ms = usb_host_now();
        CO_WAIT(co, waited(DEBOUNCE_MS));
        CO_WAIT(co, read_status());
        if (!(s_hub.change & CHANGE_CONNECTION)) {
            break;
        }
    }

    s_hub.full = false;
    for (s_hub.tries = 0; s_hub.tries < TRIES && (s_hub.status & STATUS_CONNECTED); s_hub.tries++) {
        USB_HOST_REQUEST(co, t, HUB, TO_PORT, USB_REQ_SET_FEATURE, PORT_RESET, s_hub.port, 0, NULL);
        s_hub.start_ms = usb_host_now();
        do {
            CO_WAIT(co, read_status());
        } while (!(s_hub.change & CHANGE_RESET) && !waited(RESET_TIMEOUT_MS));
        if (!(s_hub.status & STATUS_ENABLED)) {
            continue;
        }
        s_hub.start_ms = usb_host_now();
        CO_WAIT(co, waited(RECOVERY_MS));
        CO_WAIT(co, usb_host_enumerate(s_hub.port, (s_hub.status & STATUS_LOW_SPEED) ? USB_SPEED_LOW : USB_SPEED_FULL));
        if (usb_host_enumerate_result() == USB_ENUM_OK) {
            CO_RETURN(co);
        }
        if (usb_host_enumerate_result() == USB_ENUM_FULL) {
            s_hub.full = true;
            break;
        }
        CO_WAIT(co, read_status());     /* 失敗したのは、外れたためかもしれない */
    }
    if (s_hub.status & STATUS_CONNECTED) {
        /* 使えない機器は、番号0のまま残すと次の機器と混ざるので、口を閉じる */
        USB_HOST_REQUEST(co, t, HUB, TO_PORT, USB_REQ_CLEAR_FEATURE, PORT_ENABLE, s_hub.port, 0, NULL);
        usb_host_app->on_unusable(s_hub.full ? USB_UNUSABLE_FULL : USB_UNUSABLE_SILENT);
    }
    CO_END(co);
}

bool usb_host_hub_run(void)
{
    co_t *co = &s_hub.co;
    usb_transfer_t *t = &s_hub.t;

    CO_BEGIN(co);
    USB_HOST_REQUEST(co, t, HUB, USB_DIR_IN | TO_HUB, USB_REQ_GET_DESCRIPTOR, DESC_HUB << 8, 0, 9, s_hub.buf);
    if (t->result != USB_OK || t->len < 7 || s_hub.pipe == 0) {
        usb_host_app->on_unusable(USB_UNUSABLE_SILENT);
        CO_RETURN(co);
    }
    s_hub.ports = s_hub.buf[2] < PORT_MAX ? s_hub.buf[2] : PORT_MAX;
    s_hub.power_ms = s_hub.buf[5] * 2u; /* 5Vが安定するまでの時間 (2ms単位) */
    for (s_hub.port = 1; s_hub.port <= s_hub.ports; s_hub.port++) {
        USB_HOST_REQUEST(co, t, HUB, TO_PORT, USB_REQ_SET_FEATURE, PORT_POWER, s_hub.port, 0, NULL);
    }
    s_hub.start_ms = usb_host_now();
    CO_WAIT(co, waited(s_hub.power_ms + 100u));

    s_hub.changed = 0xFF;               /* 最初は、すべての口を調べる */
    for (;;) {
        for (s_hub.port = 1; s_hub.port <= s_hub.ports; s_hub.port++) {
            if (s_hub.changed >> s_hub.port & 1u) {
                CO_WAIT(co, port_run());
            }
        }
        usb_host_transfer(&s_hub.change_t, s_hub.pipe, s_hub.change_buf, s_hub.size);
        CO_WAIT(co, s_hub.change_t.result != USB_BUSY);
        s_hub.changed = s_hub.change_t.result == USB_OK && s_hub.change_t.len > 0 ? s_hub.change_buf[0] : 0;
        if (s_hub.change_t.result == USB_STALL) {
            USB_HOST_REQUEST(co, t, HUB, USB_RECIPIENT_ENDPOINT, USB_REQ_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_HALT,
                             s_hub.ep, 0, NULL);
            usb_host_clear_toggle(s_hub.pipe);
        }
        if (s_hub.change_t.result != USB_OK) {
            s_hub.start_ms = usb_host_now();
            CO_WAIT(co, waited(RETRY_MS));
            s_hub.changed = 0xFF;       /* 知らせを見逃したかもしれないので、すべて調べる */
        }
    }
    CO_END(co);
}
