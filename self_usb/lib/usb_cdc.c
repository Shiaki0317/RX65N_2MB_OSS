/* 仮想シリアルポート (CDC ACM)。割り込みとアプリの間を、2つの輪のバッファでつなぐ */
#include "usb_cdc.h"
#include "usb_hw.h"
#include "usb_os.h"

#define REQ_SET_LINE_CODING         0x20u
#define REQ_GET_LINE_CODING         0x21u
#define REQ_SET_CONTROL_LINE_STATE  0x22u
#define LINE_STATE_DTR              0x01u

_Static_assert((USB_CDC_BUFFER_SIZE & (USB_CDC_BUFFER_SIZE - 1)) == 0 && USB_CDC_BUFFER_SIZE > USB_BULK_SIZE,
               "USB_CDC_BUFFER_SIZE must be a power of 2 and larger than 64");

/* inとoutは増え続ける。差が、入っている量になる */
typedef struct {
    uint8_t  data[USB_CDC_BUFFER_SIZE];
    uint32_t in;
    uint32_t out;
} ring_t;

static ring_t s_rx;                     /* PC→マイコン */
static ring_t s_tx;                     /* マイコン→PC */
static bool   s_tx_zlp;                 /* 満杯のパケットで終わったので、長さ0のパケットが要る */
static volatile bool s_ready;
static volatile bool s_dtr;
static usb_cdc_line_coding_t s_line = { 115200, 0, 0, 8 };
static usb_cdc_line_coding_t s_line_new;    /* 受け取っている途中の値 */

static size_t ring_count(const ring_t *r)
{
    return r->in - r->out;
}

static size_t ring_space(const ring_t *r)
{
    return USB_CDC_BUFFER_SIZE - ring_count(r);
}

static void ring_put(ring_t *r, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        r->data[r->in++ % USB_CDC_BUFFER_SIZE] = data[i];
    }
}

/* 読むだけで、取り除かない (outは呼んだ側が進める) */
static void ring_peek(const ring_t *r, uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        buf[i] = r->data[(r->out + i) % USB_CDC_BUFFER_SIZE];
    }
}

static size_t min_size(size_t a, size_t b)
{
    return a < b ? a : b;
}

/* ---- 回路とバッファの間の受け渡し。割り込みの中か、ロックした状態で呼ぶ ---- */

/* 入りきらないパケットは回路に残す。回路がいっぱいになると、PCは自動で待たされる */
static bool pump_rx(void)
{
    uint8_t packet[USB_BULK_SIZE];
    bool moved = false;
    int n;

    while ((n = usb_hw_ep_read(USB_CDC_EP_OUT, packet, min_size(ring_space(&s_rx), sizeof(packet)))) >= 0) {
        ring_put(&s_rx, packet, (size_t)n);
        moved = moved || n > 0;
    }
    return moved;
}

/* finish: 続きがすぐには来ないので、長さ0のパケットが要るなら送る */
static bool pump_tx(bool finish)
{
    uint8_t packet[USB_BULK_SIZE];
    bool moved = false;

    for (;;) {
        size_t n = min_size(ring_count(&s_tx), sizeof(packet));
        if (n == 0 && !(s_tx_zlp && finish)) {
            break;
        }
        ring_peek(&s_tx, packet, n);
        if (!usb_hw_ep_write(USB_CDC_EP_IN, packet, n)) {
            break;
        }
        s_tx.out += n;
        s_tx_zlp = n == sizeof(packet);     /* 短いパケットが来るまで、PCは続きを待つことがある */
        moved = moved || n > 0;
    }
    return moved;
}

static void discard_tx(void)
{
    s_tx.out = s_tx.in;
    s_tx_zlp = false;
}

/* ---- usb_device.cから呼ばれる (割り込みの中) ---- */

static void on_configured(bool configured)
{
    s_rx.out = s_rx.in;
    discard_tx();
    s_dtr = false;
    s_ready = configured;
    usb_os_notify(USB_EVENT_RX);            /* 待っている処理に、状態を見直させる */
    usb_os_notify(USB_EVENT_TX);
}

static bool on_setup(const usb_setup_t *setup)
{
    switch (setup->bRequest) {
    case REQ_SET_LINE_CODING:
        if (setup->wLength != sizeof(s_line_new)) {
            return false;
        }
        usb_device_receive(&s_line_new, sizeof(s_line_new));
        return true;
    case REQ_GET_LINE_CODING:
        usb_device_reply(setup, &s_line, sizeof(s_line));
        return true;
    case REQ_SET_CONTROL_LINE_STATE: {
        bool dtr = (setup->wValue & LINE_STATE_DTR) != 0;
        if (s_dtr && !dtr) {                /* 閉じられた。読まれなかった分を、次に開いた人に見せない */
            discard_tx();
            usb_hw_ep_flush(USB_CDC_EP_IN);
            usb_os_notify(USB_EVENT_TX);
        }
        s_dtr = dtr;
        usb_device_ack();
        return true;
    }
    default:
        return false;
    }
}

static bool on_ep0_received(const usb_setup_t *setup)
{
    if (setup->bRequest != REQ_SET_LINE_CODING) {
        return false;
    }
    s_line = s_line_new;
    return true;
}

static void on_endpoint(uint8_t ep)
{
    if (ep == USB_CDC_EP_OUT && pump_rx()) {
        usb_os_notify(USB_EVENT_RX);
    } else if (ep == USB_CDC_EP_IN && pump_tx(true)) {
        usb_os_notify(USB_EVENT_TX);
    }
}

const usb_class_t usb_cdc_class = {
    .on_configured   = on_configured,
    .on_setup        = on_setup,
    .on_ep0_received = on_ep0_received,
    .on_endpoint     = on_endpoint,
};

/* ---- アプリから呼ぶ。割り込みを長く待たせないよう、64バイトずつロックする ---- */

size_t usb_cdc_read(void *buf, size_t size)
{
    uint8_t *p = buf;
    size_t total = 0, n;

    do {
        uint32_t key = usb_os_lock();
        if (s_ready) {
            (void)pump_rx();                /* 回路に残していた分を先に移す。0を返すのは、本当に何もないときだけ */
        }
        n = min_size(min_size(ring_count(&s_rx), size - total), USB_BULK_SIZE);
        ring_peek(&s_rx, p + total, n);
        s_rx.out += n;
        usb_os_unlock(key);
        total += n;
    } while (n > 0 && total < size);
    return total;
}

size_t usb_cdc_write(const void *data, size_t len)
{
    const uint8_t *p = data;
    size_t total = 0, n;

    do {
        uint32_t key = usb_os_lock();
        n = s_ready ? min_size(min_size(ring_space(&s_tx), len - total), USB_BULK_SIZE) : 0;
        ring_put(&s_tx, p + total, n);
        if (n > 0) {
            (void)pump_tx(total + n == len);
        }
        usb_os_unlock(key);
        total += n;
    } while (n > 0 && total < len);
    return total;
}

size_t usb_cdc_write_space(void)
{
    uint32_t key = usb_os_lock();
    size_t space = s_ready ? ring_space(&s_tx) : 0;

    usb_os_unlock(key);
    return space;
}

bool usb_cdc_is_open(void)
{
    return s_dtr;
}

usb_cdc_line_coding_t usb_cdc_line_coding(void)
{
    uint32_t key = usb_os_lock();
    usb_cdc_line_coding_t line = s_line;

    usb_os_unlock(key);
    return line;
}
