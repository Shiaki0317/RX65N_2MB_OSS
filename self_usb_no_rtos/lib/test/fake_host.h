/* PC上の試験 (make test-host) で使う、偽のUSBホスト回路と、偽の機器 (ハブ、キーボード、USBメモリ)。
 * testsのファイルから1回だけ読み込む */
#ifndef FAKE_HOST_H
#define FAKE_HOST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "usb_host_hw.h"
#include "usb_os.h"

static int s_failed, s_checked;

#define CHECK(cond) do { \
        s_checked++; \
        if (!(cond)) { s_failed++; printf("NG: %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

/* ---- 偽の機器 ---- */

typedef enum { DEV_KEYBOARD, DEV_MEMORY, DEV_HUB, DEV_OTHER } dev_kind_t;

#define FAKE_BLOCKS 64
typedef struct {
    dev_kind_t kind;
    uint16_t pid;
    bool     low_speed;
    uint8_t  ep0_size;
    bool     powered, enabled;          /* つながっている、リセットされて答えられる */
    uint8_t  address, configuration;
    bool     silent;                    /* 何を聞かれても答えない */
    int      fail_requests;             /* この回数だけ、要求に答えない */
    bool     huge;                      /* 構成記述子が長すぎる */
    /* キーボード */
    uint8_t  keys[16][8];
    int      key_count;
    bool     halted_in, halted_out;
    /* USBメモリ */
    int      not_ready;                 /* この回数だけ「まだ使えない」と答える */
    enum { MSC_COMMAND, MSC_DATA, MSC_STATUS, MSC_BROKEN } step;
    uint8_t  cbw[31];
    uint8_t  status, sense;
    int      fail_reads, stall_reads, hang_reads, bad_status;
    int      resets, reads;
    /* ハブ */
    int      ports[5];                  /* つながっている機器の番号。-1ならなし */
    uint16_t port_status[5], port_change[5];
} dev_t_;

static dev_t_   s_dev[8];
static int      s_dev_count;
static int      s_root = -1;            /* コネクタにつながっている機器 */
static uint8_t  s_disk[FAKE_BLOCKS][512];

static int add_device(dev_kind_t kind, uint16_t pid)
{
    dev_t_ *d = &s_dev[s_dev_count];

    memset(d, 0, sizeof(*d));
    d->kind = kind;
    d->pid = pid;
    d->low_speed = kind == DEV_KEYBOARD;
    d->ep0_size = kind == DEV_KEYBOARD ? 8 : 64;
    for (int i = 0; i < 5; i++) {
        d->ports[i] = -1;
    }
    return s_dev_count++;
}

static void dev_reset(dev_t_ *d)
{
    d->enabled = true;
    d->address = d->configuration = 0;
    d->halted_in = d->halted_out = false;
    d->step = MSC_COMMAND;
    for (int i = 1; i < 5; i++) {
        d->port_status[i] = d->port_change[i] = 0;
        if (d->ports[i] >= 0) {
            s_dev[d->ports[i]].enabled = false;
        }
    }
}

/* ---- 偽の回路 ---- */

typedef struct { usb_transfer_t *t; uint8_t *buf; size_t len; uint8_t addr, ep; bool open; } fake_pipe_t;
static fake_pipe_t s_pipe[10];
static usb_transfer_t *s_control;
static usb_setup_t s_setup;
static uint8_t  s_control_addr, s_control_size;
static uint8_t *s_control_buf;
static bool     s_attached, s_resetting, s_stop, s_vbus, s_low_speed;
static usb_speed_t s_speed[6];
static int      s_locked, s_notified;

void usb_os_init(void) { }
uint32_t usb_os_lock(void) { CHECK(s_locked == 0); s_locked++; return 1; }
void usb_os_unlock(uint32_t key) { CHECK(key == 1 && s_locked == 1); s_locked--; }
void usb_os_notify(usb_event_t event) { (void)event; s_notified++; }

static void fake_finish(usb_transfer_t **t, usb_result_t result, size_t len)
{
    if (*t != NULL) {
        usb_transfer_t *p = *t;
        *t = NULL;
        p->len = len;
        p->result = result;
    }
}

bool usb_host_hw_init(void) { return true; }
void usb_host_hw_vbus(bool on) { s_vbus = on; }
bool usb_host_hw_overcurrent(void) { return false; }
bool usb_host_hw_stopped(void) { return s_attached && !s_resetting && s_stop; }
void usb_host_hw_low_speed(bool use) { CHECK(s_locked == 1); s_low_speed = use; }
void usb_host_hw_set_speed(uint8_t addr, usb_speed_t speed) { CHECK(s_locked == 1 && addr <= 5); s_speed[addr] = speed; }
usb_speed_t usb_host_hw_speed(void)
{
    return !s_attached || s_root < 0 ? USB_SPEED_NONE : s_dev[s_root].low_speed ? USB_SPEED_LOW : USB_SPEED_FULL;
}
void usb_host_hw_reset(bool on)
{
    CHECK(s_locked == 1);
    s_resetting = on;
    if (on && s_root >= 0) {
        dev_reset(&s_dev[s_root]);
    }
}
void usb_host_hw_detach(void)
{
    s_attached = s_resetting = s_stop = false;
    fake_finish(&s_control, USB_GONE, 0);
    for (int i = 1; i < 10; i++) {
        fake_finish(&s_pipe[i].t, USB_GONE, 0);
        s_pipe[i].open = false;
    }
    usb_host_on_port(false);
}
void usb_host_hw_control(usb_transfer_t *t, uint8_t addr, uint8_t ep0_size, const usb_setup_t *setup, void *buf)
{
    CHECK(s_locked == 1 && s_control == NULL);
    CHECK((setup->bmRequestType & USB_DIR_IN) || setup->wLength == 0);
    t->len = 0;
    t->result = USB_BUSY;
    s_control = t;
    s_control_addr = addr;
    s_control_size = ep0_size;
    s_setup = *setup;
    s_control_buf = buf;
    if (!s_attached) {
        fake_finish(&s_control, USB_GONE, 0);
    }
}
void usb_host_hw_control_abort(usb_result_t result) { CHECK(s_locked == 1); fake_finish(&s_control, result, 0); }
uint8_t usb_host_hw_open(uint8_t addr, uint8_t ep, uint8_t type, uint16_t size, uint8_t interval_ms)
{
    (void)interval_ms;
    CHECK(s_locked == 1 && size <= 64);
    for (int i = type == USB_EP_BULK ? 1 : 6; i <= (type == USB_EP_BULK ? 5 : 9); i++) {
        if (!s_pipe[i].open) {
            s_pipe[i] = (fake_pipe_t){ .addr = addr, .ep = ep, .open = true };
            return (uint8_t)i;
        }
    }
    return 0;
}
void usb_host_hw_close(uint8_t addr)
{
    CHECK(s_locked == 1);
    for (int i = 1; i < 10; i++) {
        if (s_pipe[i].open && s_pipe[i].addr == addr) {
            fake_finish(&s_pipe[i].t, USB_GONE, 0);
            s_pipe[i].open = false;
        }
    }
    if (s_control != NULL && s_control_addr == addr) {
        fake_finish(&s_control, USB_GONE, 0);
    }
}
void usb_host_hw_start(usb_transfer_t *t, uint8_t pipe, void *buf, size_t len)
{
    CHECK(s_locked == 1);
    t->len = 0;
    t->result = USB_BUSY;
    if (!s_pipe[pipe].open) {
        t->result = USB_GONE;
        return;
    }
    CHECK(s_pipe[pipe].t == NULL);
    s_pipe[pipe].t = t;
    s_pipe[pipe].buf = buf;
    s_pipe[pipe].len = len;
}
void usb_host_hw_abort(uint8_t pipe, usb_result_t result) { CHECK(s_locked == 1); fake_finish(&s_pipe[pipe].t, result, 0); }
void usb_host_hw_clear_toggle(uint8_t pipe) { CHECK(s_locked == 1 && s_pipe[pipe].open); }

/* ---- 抜き差し ---- */

static void plug_root(int dev)
{
    s_root = dev;
    s_dev[dev].powered = true;
    s_dev[dev].enabled = false;
    s_attached = true;
    usb_host_on_port(true);
}

static void unplug_root(void)
{
    s_dev[s_root].powered = s_dev[s_root].enabled = false;
    s_root = -1;
    usb_host_hw_detach();
}

static void plug_hub(int hub, int port, int dev)
{
    s_dev[hub].ports[port] = dev;
    s_dev[dev].enabled = false;
    if (s_dev[hub].port_status[port] & 0x100) {         /* 5Vが出ている */
        s_dev[hub].port_status[port] |= s_dev[dev].low_speed ? 0x201 : 1;
        s_dev[hub].port_change[port] |= 1;
    }
}

static void unplug_hub(int hub, int port)
{
    s_dev[s_dev[hub].ports[port]].enabled = false;
    s_dev[hub].ports[port] = -1;
    s_dev[hub].port_status[port] &= (uint16_t)~0x203;
    s_dev[hub].port_change[port] |= 1;
}

/* ---- 機器の答え ---- */

/* いま、このアドレスで答えられる機器。同時に2台が答えたら、本物では混ざって壊れる */
static dev_t_ *device_by_address(uint8_t addr)
{
    dev_t_ *found = NULL;

    for (int i = 0; i < s_dev_count; i++) {
        bool reachable = i == s_root;
        for (int p = 1; s_root >= 0 && s_dev[s_root].kind == DEV_HUB && p < 5; p++) {
            reachable = reachable || (s_dev[s_root].ports[p] == i && (s_dev[s_root].port_status[p] & 2));
        }
        if (reachable && s_dev[i].enabled && s_dev[i].address == addr) {
            CHECK(found == NULL);
            found = &s_dev[i];
        }
    }
    return found;
}

static size_t make_configuration(const dev_t_ *d, uint8_t *out)
{
    /* キーボードは、音量キーなどの別のインターフェースを先に持つ */
    static const uint8_t keyboard[] = {
        9, 2, 59, 0, 2, 1, 0, 0xA0, 50,
        9, 4, 0, 0, 1, 3, 0, 0, 0,  9, 0x21, 0x10, 1, 0, 1, 0x22, 50, 0,  7, 5, 0x82, 3, 4, 0, 10,
        9, 4, 1, 0, 1, 3, 1, 1, 0,  9, 0x21, 0x10, 1, 0, 1, 0x22, 63, 0,  7, 5, 0x81, 3, 8, 0, 10 };
    static const uint8_t memory[] = {
        9, 2, 32, 0, 1, 1, 0, 0x80, 50,  9, 4, 0, 0, 2, 8, 6, 0x50, 0,
        7, 5, 0x81, 2, 64, 0, 0,  7, 5, 0x02, 2, 64, 0, 0 };
    static const uint8_t hub[] = {
        9, 2, 25, 0, 1, 1, 0, 0xE0, 50,  9, 4, 0, 0, 1, 9, 0, 0, 0,  7, 5, 0x81, 3, 1, 0, 255 };
    static const uint8_t other[] = { 9, 2, 18, 0, 1, 1, 0, 0x80, 50,  9, 4, 0, 0, 0, 14, 1, 0, 0 };
    const uint8_t *src[] = { keyboard, memory, hub, other };
    const size_t len[] = { sizeof(keyboard), sizeof(memory), sizeof(hub), sizeof(other) };

    memcpy(out, src[d->kind], len[d->kind]);
    if (d->huge) {
        out[3] = 0x10;
    }
    return len[d->kind];
}

/* 答えの長さ。STALLなら-1、答えなければ-2 */
static int answer_request(dev_t_ *d, const usb_setup_t *s, uint8_t *out)
{
    if (d == NULL || d->silent) {
        return -2;
    }
    if (d->fail_requests > 0) {
        d->fail_requests--;
        return -2;
    }
    CHECK(s_control_size == d->ep0_size || (s_control_addr == 0 && s_control_size == 8));
    CHECK((s_speed[s_control_addr] == USB_SPEED_LOW) == d->low_speed);
    CHECK(!d->low_speed || s_low_speed);
    if ((s->bmRequestType & 0x60) == 0) {
        switch (s->bRequest) {
        case USB_REQ_SET_ADDRESS:
            d->address = (uint8_t)s->wValue;
            return 0;
        case USB_REQ_SET_CONFIGURATION:
            CHECK(s->wValue == 1);
            d->configuration = 1;
            return 0;
        case USB_REQ_CLEAR_FEATURE:
            CHECK((s->bmRequestType & 0x1F) == USB_RECIPIENT_ENDPOINT && s->wValue == 0);
            if (d->step != MSC_BROKEN) {
                *(s->wIndex & 0x80 ? &d->halted_in : &d->halted_out) = false;
            }
            return 0;
        case USB_REQ_GET_DESCRIPTOR:
            if (s->wValue >> 8 == USB_DESC_DEVICE) {
                const uint8_t desc[18] = { 18, 1, 0, 2, d->kind == DEV_HUB ? 9 : 0, 0, 0, d->ep0_size, 0xFE, 0xCA,
                                           (uint8_t)d->pid, (uint8_t)(d->pid >> 8), 0, 1, 0, 0, 0, 1 };
                memcpy(out, desc, 18);
                return 18;
            }
            return s->wValue >> 8 == USB_DESC_CONFIGURATION ? (int)make_configuration(d, out) : -1;
        default:
            return -1;
        }
    }
    CHECK(d->configuration == 1);
    if (d->kind == DEV_KEYBOARD) {
        CHECK(s->wIndex == 1);                          /* キーボードのインターフェースに送る */
        return s->bRequest == 0x0B ? 0 : -1;            /* SET_IDLEには対応していない */
    }
    if (d->kind == DEV_MEMORY) {
        if (s->bRequest == 0xFF) {
            d->step = MSC_COMMAND;
            d->resets++;
            return 0;
        }
        return -1;                                      /* GET_MAX_LUNには対応していない */
    }
    uint8_t port = (uint8_t)s->wIndex;
    if (s->bRequest == USB_REQ_GET_DESCRIPTOR) {
        memcpy(out, (uint8_t[9]){ 9, 0x29, 4, 0, 0, 25, 100, 0, 0xFF }, 9);
        return 9;
    }
    CHECK(port >= 1 && port <= 4);
    uint16_t *status = &d->port_status[port], *change = &d->port_change[port];
    if (s->bRequest == USB_REQ_GET_STATUS) {
        memcpy(out, (uint8_t[4]){ (uint8_t)*status, (uint8_t)(*status >> 8), (uint8_t)*change, (uint8_t)(*change >> 8) }, 4);
        return 4;
    }
    if (s->bRequest == USB_REQ_SET_FEATURE && s->wValue == 8 && !(*status & 0x100)) {
        *status |= 0x100;
        if (d->ports[port] >= 0) {
            plug_hub((int)(d - s_dev), port, d->ports[port]);
        }
    } else if (s->bRequest == USB_REQ_SET_FEATURE && s->wValue == 4 && (*status & 1)) {
        dev_reset(&s_dev[d->ports[port]]);
        *status |= 2;
        *change |= 0x10;
    } else if (s->bRequest == USB_REQ_CLEAR_FEATURE && s->wValue >= 16) {
        *change &= (uint16_t)~(1u << (s->wValue - 16));
    } else if (s->bRequest == USB_REQ_CLEAR_FEATURE && s->wValue == 1) {
        *status &= (uint16_t)~2u;
    }
    return 0;
}

static uint32_t cbw_length(const dev_t_ *d)
{
    return d->cbw[8] | (uint32_t)d->cbw[9] << 8 | (uint32_t)d->cbw[10] << 16;
}

/* USBメモリのIN。答えの長さ、STALLなら-1、まだなら-3 */
static int memory_in(dev_t_ *d, uint8_t *out)
{
    const uint8_t *c = d->cbw + 15;

    if (d->step == MSC_DATA) {
        d->step = MSC_STATUS;
        switch (c[0]) {
        case 0x12: memset(out, ' ', 36); return 36;
        case 0x03: memset(out, 0, 18); out[2] = d->sense; d->sense = 0; return 18;
        case 0x25: memcpy(out, (uint8_t[8]){ 0, 0, 0, FAKE_BLOCKS - 1, 0, 0, 2, 0 }, 8); return 8;
        default:
            d->reads++;
            CHECK(c[0] == 0x28 && c[5] < FAKE_BLOCKS && cbw_length(d) == 512);
            if (d->hang_reads > 0) {
                d->hang_reads--;
                d->step = MSC_BROKEN;
                return -3;
            }
            if (d->fail_reads > 0) {                    /* 失敗したが、データは送る */
                d->fail_reads--;
                d->status = 1;
            }
            if (d->stall_reads > 0) {                   /* 送るデータがなく、失敗した */
                d->stall_reads--;
                d->status = 1;
                d->halted_in = true;
                return -1;
            }
            memcpy(out, s_disk[c[5]], 512);
            return 512;
        }
    }
    if (d->step == MSC_STATUS) {
        memset(out, 0, 13);
        memcpy(out, "USBS", 4);
        memcpy(out + 4, d->cbw + 4, 4);
        out[12] = d->status;
        d->step = MSC_COMMAND;
        if (d->bad_status > 0) {
            d->bad_status--;
            out[4] ^= 0xFF;
            d->step = MSC_BROKEN;
        }
        return 13;
    }
    return -3;
}

static void memory_out(dev_t_ *d, const uint8_t *data, size_t len)
{
    if (d->step != MSC_COMMAND) {
        return;
    }
    CHECK(len == 31 && memcmp(data, "USBC", 4) == 0);
    memcpy(d->cbw, data, 31);
    d->status = 0;
    if (data[15] == 0x00 && d->not_ready > 0) {
        d->not_ready--;
        d->status = 1;
        d->sense = 2;
    }
    d->step = cbw_length(d) > 0 ? MSC_DATA : MSC_STATUS;
}

/* 途中の転送を、1つずつ進める */
static void fake_run(void)
{
    static uint8_t out[1024];

    if (s_control != NULL) {
        int n = answer_request(device_by_address(s_control_addr), &s_setup, out);
        if (n >= 0) {
            n = n < s_setup.wLength ? n : s_setup.wLength;
            if (n > 0) {
                memcpy(s_control_buf, out, (size_t)n);
            }
            fake_finish(&s_control, USB_OK, (size_t)n);
        } else {
            fake_finish(&s_control, n == -1 ? USB_STALL : USB_ERROR, 0);
        }
    }
    for (int i = 1; i < 10; i++) {
        fake_pipe_t *p = &s_pipe[i];
        dev_t_ *d = p->open && p->t != NULL ? device_by_address(p->addr) : NULL;
        int n = -3;

        if (!p->open || p->t == NULL) {
            continue;
        }
        if (d == NULL) {
            fake_finish(&p->t, USB_ERROR, 0);
            continue;
        }
        if ((p->ep & 0x80) ? d->halted_in : d->halted_out) {
            fake_finish(&p->t, USB_STALL, 0);
        } else if (!(p->ep & 0x80)) {
            memory_out(d, p->buf, p->len);
            fake_finish(&p->t, USB_OK, p->len);
        } else if (d->kind == DEV_KEYBOARD && d->key_count > 0) {
            memcpy(out, d->keys[0], 8);
            memmove(d->keys[0], d->keys[1], sizeof(d->keys) - 8);
            d->key_count--;
            n = 8;
        } else if (d->kind == DEV_MEMORY) {
            n = memory_in(d, out);
        } else if (d->kind == DEV_HUB) {
            out[0] = 0;
            for (int k = 1; k < 5; k++) {
                out[0] |= (uint8_t)((d->port_change[k] != 0) << k);
            }
            n = out[0] ? 1 : -3;
        }
        if (n == -1) {
            fake_finish(&p->t, USB_STALL, 0);
        } else if (n >= 0) {
            CHECK((size_t)n <= p->len);
            memcpy(p->buf, out, (size_t)n);
            fake_finish(&p->t, USB_OK, (size_t)n);
        }
    }
}

static int test_result(void)
{
    if (s_failed) {
        printf("NG: %d件中%d件が不合格\n", s_checked, s_failed);
        return 1;
    }
    printf("OK: PC上の検証はすべて合格 (%d件)\n", s_checked);
    return 0;
}

#endif
