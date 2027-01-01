/* lib/usb_device.cとlib/usb_cdc.cを、PCの上で試す。usb_hw.cとusb_os.hの中身は、ここにある偽物で置き換える */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "usb_cdc.h"
#include "usb_descriptors.h"
#include "usb_hw.h"
#include "usb_os.h"

static int s_failed, s_checked;

#define CHECK(cond) do { \
        s_checked++; \
        if (!(cond)) { s_failed++; printf("NG: %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

/* ---- 偽の回路。バルクは実物と同じく2面のバッファを持つ ---- */

enum { NONE, SENT, ACKED, STALLED, RECEIVING };
static int      s_answer;               /* 直前の要求への答え */
static uint8_t  s_reply[512];
static size_t   s_reply_len;
static bool     s_reply_zlp;
static uint8_t *s_receive;
static size_t   s_receive_len;

typedef struct { uint8_t data[64]; size_t len; } packet_t;
static packet_t s_out[2], s_in[2];
static int      s_out_count, s_in_count;
static bool     s_open[256], s_stalled[256];
static int      s_locked, s_notified[USB_EVENT_COUNT];

static int s_wakeups;

void usb_hw_attach(bool attach) { CHECK(s_locked == 1); usb_device_on_vbus(attach); }
void usb_hw_wakeup(void) { CHECK(s_locked == 1); s_wakeups++; }
bool usb_hw_init(void) { usb_device_on_vbus(true); return true; }
void usb_hw_ep0_send(const void *data, size_t len, bool zlp)
{
    memcpy(s_reply, data, len);
    s_reply_len = len;
    s_reply_zlp = zlp;
    s_answer = SENT;
}
void usb_hw_ep0_receive(void *buf, size_t len) { s_receive = buf; s_receive_len = len; s_answer = RECEIVING; }
void usb_hw_ep0_ack(void) { s_answer = ACKED; }
void usb_hw_ep0_stall(void) { s_answer = STALLED; }
bool usb_hw_ep_open(uint8_t ep, uint8_t type, uint16_t size)
{
    CHECK(type == (ep == 0x81 ? USB_EP_INTERRUPT : USB_EP_BULK));
    CHECK(size == (ep == 0x81 ? 16 : 64));
    s_open[ep] = true;
    s_stalled[ep] = false;
    return true;
}
void usb_hw_ep_close_all(void)
{
    memset(s_open, 0, sizeof(s_open));
    s_out_count = s_in_count = 0;
}
int usb_hw_ep_read(uint8_t ep, void *buf, size_t space)
{
    CHECK(ep == USB_CDC_EP_OUT);
    if (!s_open[ep] || s_out_count == 0 || s_out[0].len > space) {
        return -1;
    }
    int n = (int)s_out[0].len;
    memcpy(buf, s_out[0].data, s_out[0].len);
    s_out[0] = s_out[1];
    s_out_count--;
    return n;
}
bool usb_hw_ep_write(uint8_t ep, const void *data, size_t len)
{
    CHECK(ep == USB_CDC_EP_IN && len <= 64);
    if (!s_open[ep] || s_stalled[ep] || s_in_count == 2) {
        return false;
    }
    memcpy(s_in[s_in_count].data, data, len);
    s_in[s_in_count++].len = len;
    return true;
}
void usb_hw_ep_flush(uint8_t ep) { if (ep == USB_CDC_EP_IN) { s_in_count = 0; } }
void usb_hw_ep_stall(uint8_t ep) { s_stalled[ep] = true; }
void usb_hw_ep_clear_stall(uint8_t ep)
{
    s_stalled[ep] = false;
    usb_hw_ep_flush(ep);                /* 実物と同じく、回路に残っている分は捨てる */
}
bool usb_hw_ep_is_open(uint8_t ep) { return s_open[ep]; }
bool usb_hw_ep_is_stalled(uint8_t ep) { return s_stalled[ep]; }

void usb_os_init(void) { }
uint32_t usb_os_lock(void) { CHECK(s_locked == 0); s_locked++; return 1; }
void usb_os_unlock(uint32_t key) { CHECK(key == 1 && s_locked == 1); s_locked--; }
void usb_os_notify(usb_event_t event) { s_notified[event]++; }

/* ---- PCの役 ---- */

static int request(uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint16_t length)
{
    usb_setup_t setup = { type, req, value, index, length };

    s_answer = NONE;
    usb_device_on_setup(&setup);
    CHECK(s_answer != NONE);
    return s_answer;
}

/* 1パケット送る。回路のバッファが満杯ならfalse (実物ではPCが待たされる) */
static bool host_send(const uint8_t *data, size_t len)
{
    if (s_out_count == 2) {
        return false;
    }
    memcpy(s_out[s_out_count].data, data, len);
    s_out[s_out_count++].len = len;
    usb_device_on_endpoint(USB_CDC_EP_OUT);
    return true;
}

/* 1パケット受け取る。なければ-1 */
static int host_receive(uint8_t *buf)
{
    if (s_in_count == 0) {
        return -1;
    }
    int n = (int)s_in[0].len;
    memcpy(buf, s_in[0].data, s_in[0].len);
    s_in[0] = s_in[1];
    s_in_count--;
    usb_device_on_endpoint(USB_CDC_EP_IN);
    return n;
}

/* ---- 試験 ---- */

static void test_enumeration(void)
{
    CHECK(usb_device_state() == USB_ATTACHED);
    usb_device_on_reset();
    CHECK(usb_cdc_write("x", 1) == 0 && usb_cdc_write_space() == 0);    /* 認識される前は預からない */

    CHECK(request(0x80, 6, 0x0100, 0, 64) == SENT && s_reply_len == 18 && !s_reply_zlp);
    CHECK(s_reply[0] == 18 && s_reply[1] == 1 && s_reply[7] == 64);
    CHECK(request(0x80, 6, 0x0100, 0, 8) == SENT && s_reply_len == 8);      /* 求められた長さまで */
    CHECK(request(0x80, 6, 0x0200, 0, 9) == SENT && s_reply_len == 9);
    CHECK(s_reply[2] == 75 && s_reply[3] == 0);
    CHECK(request(0x80, 6, 0x0200, 0, 255) == SENT && s_reply_len == 75 && !s_reply_zlp);
    size_t pos = 0;
    int interfaces = 0, endpoints = 0;
    while (pos < s_reply_len && s_reply[pos] != 0) {        /* 長さをたどると、ちょうど終わりに着く */
        interfaces += s_reply[pos + 1] == USB_DESC_INTERFACE;
        endpoints += s_reply[pos + 1] == USB_DESC_ENDPOINT;
        pos += s_reply[pos];
    }
    CHECK(pos == 75 && interfaces == s_reply[4] && endpoints == 3);

    CHECK(request(0x80, 6, 0x0300, 0, 255) == SENT && s_reply_len == 4 && s_reply[2] == 9 && s_reply[3] == 4);
    CHECK(request(0x80, 6, 0x0301, 0x0409, 255) == SENT && s_reply_len == 2 + 2 * strlen("RX65N Study"));
    CHECK(s_reply[2] == 'R' && s_reply[3] == 0 && s_reply[4] == 'X');
    CHECK(request(0x80, 6, 0x0305, 0x0409, 255) == STALLED);                /* ない文字列 */
    CHECK(request(0x80, 6, 0x0600, 0, 10) == STALLED);                      /* ハイスピード用 */
    CHECK(request(0x80, 6, 0x0201, 0, 9) == STALLED);                       /* 2番目の構成 */
    CHECK(request(0x40, 1, 0, 0, 0) == STALLED);                            /* ベンダー要求 */

    /* 構成を選ぶ前は、インターフェースもエンドポイントも使えない */
    CHECK(request(0x21, 0x22, 1, 0, 0) == STALLED);
    CHECK(request(0x81, 0, 0, 0, 2) == STALLED);
    CHECK(request(0x82, 0, 0, 0x82, 2) == STALLED);
    CHECK(request(0x80, 8, 0, 0, 1) == SENT && s_reply[0] == 0);

    CHECK(request(0x00, 9, 2, 0, 0) == STALLED && usb_device_state() == USB_ATTACHED);
    int before = s_notified[USB_EVENT_STATE];
    CHECK(request(0x00, 9, 1, 0, 0) == ACKED && usb_device_state() == USB_CONFIGURED);
    CHECK(s_notified[USB_EVENT_STATE] > before);
    CHECK(s_open[0x81] && s_open[0x02] && s_open[0x82]);
    CHECK(request(0x80, 8, 0, 0, 1) == SENT && s_reply[0] == 1);
}

static void test_standard_requests(void)
{
    CHECK(request(0x80, 0, 0, 0, 2) == SENT && s_reply_len == 2 && s_reply[0] == 1);    /* 自己給電 */
    CHECK(request(0x81, 10, 0, 1, 1) == SENT && s_reply_len == 1 && s_reply[0] == 0);
    CHECK(request(0x01, 11, 0, 1, 0) == ACKED);
    CHECK(request(0x01, 11, 1, 1, 0) == STALLED);           /* ない代替設定 */
    CHECK(request(0x81, 10, 0, 2, 1) == STALLED);           /* ないインターフェース */

    CHECK(request(0x02, 3, 0, 0x82, 0) == ACKED && s_stalled[0x82]);
    CHECK(request(0x82, 0, 0, 0x82, 2) == SENT && s_reply[0] == 1);
    CHECK(request(0x02, 1, 0, 0x82, 0) == ACKED && !s_stalled[0x82]);
    CHECK(request(0x82, 0, 0, 0x82, 2) == SENT && s_reply[0] == 0);

    /* 停止中に預けたデータは、解除した後に送られる */
    uint8_t got[64];
    CHECK(request(0x02, 3, 0, 0x82, 0) == ACKED);
    CHECK(usb_cdc_write("halted", 6) == 6 && s_in_count == 0);
    CHECK(request(0x02, 1, 0, 0x82, 0) == ACKED);
    CHECK(host_receive(got) == 6 && memcmp(got, "halted", 6) == 0);

    CHECK(request(0x02, 3, 0, 0x83, 0) == STALLED);         /* ないエンドポイント */
    CHECK(request(0x82, 0, 0, 0x00, 2) == SENT && s_reply[0] == 0);
    CHECK(request(0x00, 3, 2, 0, 0) == STALLED);            /* 試験モード (ハイスピード用) */
}

static void test_cdc_requests(void)
{
    static const uint8_t coding[7] = { 0x00, 0xC2, 0x01, 0x00, 2, 1, 7 };   /* 115200 */
    usb_cdc_line_coding_t line;

    CHECK(request(0x21, 0x20, 0, 0, 7) == RECEIVING && s_receive_len == 7);
    line = usb_cdc_line_coding();
    CHECK(line.data_bits == 8);                             /* 届き終わるまで変わらない */
    memcpy(s_receive, coding, 7);
    CHECK(usb_device_on_ep0_received());
    line = usb_cdc_line_coding();
    CHECK(line.baud == 115200 && line.stop_bits == 2 && line.parity == 1 && line.data_bits == 7);
    CHECK(request(0xA1, 0x21, 0, 0, 7) == SENT && s_reply_len == 7 && memcmp(s_reply, coding, 7) == 0);
    CHECK(request(0x21, 0x20, 0, 0, 6) == STALLED);
    CHECK(request(0x21, 0x23, 0, 0, 0) == STALLED);         /* ブレーク信号 */
    CHECK(!usb_cdc_is_open() && request(0x21, 0x22, 3, 0, 0) == ACKED && usb_cdc_is_open());
}

/* 満杯のパケットで終わるときだけ、長さ0のパケットが続く */
static void test_packets(void)
{
    static const size_t lengths[] = { 1, 63, 64, 65, 128, 129, 512 };
    uint8_t data[512], got[64];

    for (size_t i = 0; i < sizeof(data); i++) {
        data[i] = (uint8_t)(i * 7);
    }
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        size_t len = lengths[i], total = 0;
        int n, last = -1;

        CHECK(usb_cdc_write(data, len) == len);
        while ((n = host_receive(got)) >= 0) {
            CHECK(memcmp(got, data + total, (size_t)n) == 0);
            total += (size_t)n;
            last = n;
        }
        CHECK(total == len && last >= 0 && last < 64);
    }
    /* PCが読まなければ、バッファと回路の2面が埋まった所で止まる */
    size_t sent = 0, n;
    while ((n = usb_cdc_write(data, sizeof(data))) > 0) {
        sent += n;
    }
    CHECK(sent == USB_CDC_BUFFER_SIZE + 128 && usb_cdc_write_space() == 0);

    /* ポートを閉じると、読まれなかった分は捨てる */
    CHECK(request(0x21, 0x22, 0, 0, 0) == ACKED && !usb_cdc_is_open());
    CHECK(host_receive(got) < 0 && usb_cdc_write_space() == USB_CDC_BUFFER_SIZE);
    CHECK(request(0x21, 0x22, 1, 0, 0) == ACKED);

    /* 長さ0のパケットは、データとして扱わない */
    int before = s_notified[USB_EVENT_RX];
    CHECK(host_send(data, 0) && s_out_count == 0 && s_notified[USB_EVENT_RX] == before);
    CHECK(usb_cdc_read(got, sizeof(got)) == 0);
}

/* 送る、読む、返す、受け取るを、でたらめな順と長さで行う。内容が1バイトも変わらないことを確かめる */
static void test_random_echo(void)
{
    enum { TOTAL = 2000000 };
    size_t sent = 0, received = 0, held = 0, held_pos = 0;
    uint8_t out[64], in[64], app[300];
    long stuck = 0;

    srand(1);
    while (received < TOTAL && stuck++ < 1000000) {
        int action = rand() % 4;
        if (action == 0 && sent < TOTAL) {
            size_t len = (size_t)(rand() % 65);
            len = len < TOTAL - sent ? len : TOTAL - sent;
            for (size_t i = 0; i < len; i++) {
                out[i] = (uint8_t)((sent + i) * 31 >> 3);
            }
            if (host_send(out, len)) {
                sent += len;
                stuck = 0;
            }
        } else if (action == 1 && held == 0) {
            held = usb_cdc_read(app, (size_t)(rand() % (int)sizeof(app)) + 1);
            held_pos = 0;
        } else if (action == 2 && held > 0) {
            size_t n = usb_cdc_write(app + held_pos, held);
            held_pos += n;
            held -= n;
        } else if (action == 3) {
            int n = host_receive(in);
            for (int i = 0; i < n; i++) {
                if (in[i] != (uint8_t)((received + (size_t)i) * 31 >> 3)) {
                    CHECK(!"echo data mismatch");
                    return;
                }
            }
            received += n > 0 ? (size_t)n : 0;
            stuck = n > 0 ? 0 : stuck;
        }
    }
    CHECK(received == TOTAL);
}

/* 回路に残ったパケットは、新しい割り込みがなくても読める */
static void test_parked_packets(void)
{
    uint8_t data[64] = { 0 }, buf[64];
    size_t sent = 0, got = 0, n;

    while (host_send(data, 64)) {
        sent += 64;
    }
    CHECK(sent == USB_CDC_BUFFER_SIZE + 128);
    while ((n = usb_cdc_read(buf, sizeof(buf))) > 0) {
        got += n;
    }
    CHECK(got == sent);
}

/* PCを起こせるのは、休止中で、PCが許しているときだけ */
static void test_remote_wakeup(void)
{
    CHECK(request(0x80, 6, 0x0200, 0, 9) == SENT && (s_reply[7] & 0x20));
    CHECK(!usb_device_wakeup());
    usb_device_on_suspend(true);
    CHECK(!usb_device_wakeup() && s_wakeups == 0);          /* 許されていない */
    usb_device_on_suspend(false);

    CHECK(request(0x00, 3, 1, 0, 0) == ACKED);
    CHECK(request(0x80, 0, 0, 0, 2) == SENT && s_reply[0] == 3);
    CHECK(!usb_device_wakeup() && s_wakeups == 0);          /* 休止していない */
    usb_device_on_suspend(true);
    CHECK(usb_device_wakeup() && s_wakeups == 1);
    usb_device_on_suspend(false);

    CHECK(request(0x00, 1, 1, 0, 0) == ACKED);
    CHECK(request(0x80, 0, 0, 0, 2) == SENT && s_reply[0] == 1);
    usb_device_on_suspend(true);
    CHECK(!usb_device_wakeup() && s_wakeups == 1);
    usb_device_on_suspend(false);

    /* 許可は、バスリセットで消える */
    CHECK(request(0x00, 3, 1, 0, 0) == ACKED);
    usb_device_on_reset();
    usb_device_on_suspend(true);
    CHECK(!usb_device_wakeup() && s_wakeups == 1);
    usb_device_on_suspend(false);
    CHECK(request(0, 9, 1, 0, 0) == ACKED);
}

static void test_disconnect(void)
{
    uint8_t buf[64] = { 0 };

    usb_device_on_suspend(true);
    CHECK(usb_device_state() == USB_SUSPENDED);
    usb_device_on_suspend(false);
    CHECK(usb_device_state() == USB_CONFIGURED);

    /* 前の接続の残りは、次の接続に持ち越さない */
    CHECK(host_send(buf, 10) && usb_cdc_write(buf, 64) == 64);
    usb_device_on_vbus(false);
    CHECK(usb_device_state() == USB_DETACHED && !s_open[0x82] && !usb_cdc_is_open());
    CHECK(usb_cdc_write(buf, 1) == 0 && usb_cdc_read(buf, 64) == 0);
    usb_device_on_vbus(true);
    usb_device_on_reset();
    CHECK(usb_device_state() == USB_ATTACHED && request(0, 9, 1, 0, 0) == ACKED);
    CHECK(usb_cdc_read(buf, 64) == 0 && host_receive(buf) < 0);
    CHECK(usb_cdc_write_space() == USB_CDC_BUFFER_SIZE);

    usb_device_attach(false);                               /* わざと切り離す */
    CHECK(usb_device_state() == USB_DETACHED);
    usb_device_attach(true);
    CHECK(usb_device_state() == USB_ATTACHED && request(0, 9, 1, 0, 0) == ACKED);

    CHECK(request(0, 9, 0, 0, 0) == ACKED && usb_device_state() == USB_ATTACHED);   /* 構成0 = 使わない */
    CHECK(request(0, 9, 1, 0, 0) == ACKED);
    usb_device_on_reset();
    CHECK(usb_device_state() == USB_ATTACHED && !s_open[0x02]);
}

int main(void)
{
    CHECK(usb_device_init(&usb_descriptors, &usb_cdc_class));
    test_enumeration();
    test_standard_requests();
    test_cdc_requests();
    test_packets();
    test_random_echo();
    test_parked_packets();
    test_remote_wakeup();
    test_disconnect();
    if (s_failed) {
        printf("NG: %d件中%d件が不合格\n", s_checked, s_failed);
        return 1;
    }
    printf("OK: PC上の検証はすべて合格 (%d件)\n", s_checked);
    return 0;
}
