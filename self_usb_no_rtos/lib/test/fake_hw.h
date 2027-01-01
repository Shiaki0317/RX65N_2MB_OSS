/* PC上の試験 (make test-host) で使う、偽のUSB回路とPCの役。testsのファイルから1回だけ読み込む */
#ifndef FAKE_HW_H
#define FAKE_HW_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "usb_hw.h"
#include "usb_os.h"

static int s_failed, s_checked;

#define CHECK(cond) do { \
        s_checked++; \
        if (!(cond)) { s_failed++; printf("NG: %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

/* ---- 偽の回路。バルクは2面、インタラプトは1面のバッファを持つ ---- */

enum { NONE, SENT, ACKED, STALLED, RECEIVING };
static int      s_answer;               /* 直前の要求への答え */
static uint8_t  s_reply[512];
static size_t   s_reply_len;
static uint8_t *s_receive;

typedef struct { uint8_t data[64]; size_t len; } packet_t;
typedef struct { bool open, stalled; int planes, count; packet_t packet[2]; } fake_ep_t;
static fake_ep_t s_ep[256];
static int       s_locked, s_wakeups;

bool usb_hw_init(void) { usb_device_on_vbus(true); return true; }
void usb_hw_attach(bool attach) { CHECK(s_locked == 1); usb_device_on_vbus(attach); }
void usb_hw_wakeup(void) { CHECK(s_locked == 1); s_wakeups++; }
void usb_hw_ep0_send(const void *data, size_t len, bool zlp)
{
    (void)zlp;
    memcpy(s_reply, data, len);
    s_reply_len = len;
    s_answer = SENT;
}
void usb_hw_ep0_receive(void *buf, size_t len) { (void)len; s_receive = buf; s_answer = RECEIVING; }
void usb_hw_ep0_ack(void) { s_answer = ACKED; }
void usb_hw_ep0_stall(void) { s_answer = STALLED; }
bool usb_hw_ep_open(uint8_t ep, uint8_t type, uint16_t size)
{
    CHECK(size <= 64);
    s_ep[ep] = (fake_ep_t){ .open = true, .planes = type == USB_EP_BULK ? 2 : 1 };
    return true;
}
void usb_hw_ep_close_all(void) { memset(s_ep, 0, sizeof(s_ep)); }

static bool fake_push(fake_ep_t *e, const void *data, size_t len)
{
    if (!e->open || e->count == e->planes) {
        return false;
    }
    if (len > 0) {
        memcpy(e->packet[e->count].data, data, len);
    }
    e->packet[e->count++].len = len;
    return true;
}
static int fake_pop(fake_ep_t *e, void *buf, size_t space)
{
    if (!e->open || e->count == 0 || e->packet[0].len > space) {
        return -1;
    }
    int n = (int)e->packet[0].len;
    memcpy(buf, e->packet[0].data, (size_t)n);
    e->packet[0] = e->packet[1];
    e->count--;
    return n;
}
int  usb_hw_ep_read(uint8_t ep, void *buf, size_t space) { return fake_pop(&s_ep[ep], buf, space); }
bool usb_hw_ep_write(uint8_t ep, const void *data, size_t len)
{
    return !s_ep[ep].stalled && fake_push(&s_ep[ep], data, len);
}
void usb_hw_ep_flush(uint8_t ep) { s_ep[ep].count = 0; }
void usb_hw_ep_stall(uint8_t ep) { s_ep[ep].stalled = true; }
void usb_hw_ep_clear_stall(uint8_t ep) { s_ep[ep].stalled = false; s_ep[ep].count = 0; }
bool usb_hw_ep_is_open(uint8_t ep) { return s_ep[ep].open; }
bool usb_hw_ep_is_stalled(uint8_t ep) { return s_ep[ep].stalled; }

void usb_os_init(void) { }
uint32_t usb_os_lock(void) { CHECK(s_locked == 0); s_locked++; return 1; }
void usb_os_unlock(uint32_t key) { CHECK(key == 1 && s_locked == 1); s_locked--; }
void usb_os_notify(usb_event_t event) { (void)event; }

/* ---- PCの役 ---- */

static int request(uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint16_t length)
{
    usb_setup_t setup = { type, req, value, index, length };

    s_answer = NONE;
    usb_device_on_setup(&setup);
    CHECK(s_answer != NONE);
    return s_answer;
}

enum { HOST_NAK = -1, HOST_STALL = -2 };

/* 1パケット送る。送れた長さか、HOST_NAK、HOST_STALL */
static inline int host_send(uint8_t ep, const void *data, size_t len)
{
    if (s_ep[ep].stalled) {
        return HOST_STALL;
    }
    if (!fake_push(&s_ep[ep], data, len)) {
        return HOST_NAK;
    }
    usb_device_on_endpoint(ep);
    return (int)len;
}

/* 1パケット受け取る */
static inline int host_receive(uint8_t ep, void *buf)
{
    if (s_ep[ep].stalled) {
        return HOST_STALL;
    }
    int n = fake_pop(&s_ep[ep], buf, 64);
    if (n >= 0) {
        usb_device_on_endpoint(ep);
    }
    return n;
}

static inline int test_result(void)
{
    if (s_failed) {
        printf("NG: %d件中%d件が不合格\n", s_checked, s_failed);
        return 1;
    }
    printf("OK: PC上の検証はすべて合格 (%d件)\n", s_checked);
    return 0;
}

#endif
