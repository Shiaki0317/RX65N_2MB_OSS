/* USBメモリ (ホスト側)。命令 (CBW) → データ → 結果 (CSW) の順に、1つずつ行う */
#include <string.h>
#include "usb_host_msc.h"
#include "usb_os.h"

#define TO_INTERFACE        (USB_REQ_TYPE_CLASS | USB_RECIPIENT_INTERFACE)
#define REQ_RESET           0xFFu
#define REQ_GET_MAX_LUN     0xFEu

#define CBW_SIGNATURE       0x43425355u     /* "USBC" */
#define CSW_SIGNATURE       0x53425355u     /* "USBS" */

#define SCSI_TEST_UNIT_READY    0x00u
#define SCSI_REQUEST_SENSE      0x03u
#define SCSI_INQUIRY            0x12u
#define SCSI_READ_CAPACITY      0x25u
#define SCSI_READ_10            0x28u

#define COMMAND_TIMEOUT_MS  5000u
#define READY_TRIES         100u            /* 使えるようになるまで、100msごとに確かめる回数 */
#define READ_TRIES          3u
#define RETRY_MS            100u

typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint32_t tag;
    uint32_t length;
    uint8_t  flags;
    uint8_t  lun;
    uint8_t  command_length;
    uint8_t  command[16];
} cbw_t;

typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint32_t tag;
    uint32_t residue;
    uint8_t  status;
} csw_t;

_Static_assert(sizeof(cbw_t) == 31 && sizeof(csw_t) == 13, "CBW/CSW layout is wrong");

typedef struct {
    co_t     co, command_co, clear_co;
    usb_transfer_t t, control;
    bool     used;
    uint8_t  interface;
    uint8_t  ep_in, ep_out;
    uint8_t  pipe_in, pipe_out;
    uint32_t start_ms;
    unsigned tries;

    /* 途中の命令 */
    cbw_t    cbw;
    csw_t    csw;
    void    *data;
    uint32_t got;                       /* 受け取ったデータの長さ */
    bool     ok;
    uint8_t  reply[36];

    /* アプリからの頼み。別のタスクと共有する */
    volatile bool ready;
    volatile bool reading;
    uint32_t block;
    void    *buf;
    uint32_t block_count, block_size;
} memory_t;

static memory_t s_memory[USB_HOST_DEVICE_MAX + 1];

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static bool msc_open(uint8_t addr, const uint8_t *config, size_t len)
{
    memory_t *m = &s_memory[addr];
    const uint8_t *interface = usb_host_find_interface(config, len, 0x08, 0x06, 0x50);  /* 記憶装置、SCSI、バルクだけ */
    const uint8_t *in = interface ? usb_host_find_endpoint(config, len, interface, USB_EP_BULK, USB_DIR_IN) : NULL;
    const uint8_t *out = interface ? usb_host_find_endpoint(config, len, interface, USB_EP_BULK, 0) : NULL;

    *m = (memory_t){ 0 };
    if (in == NULL || out == NULL) {
        return false;
    }
    m->pipe_in = usb_host_open_endpoint(addr, in);
    m->pipe_out = usb_host_open_endpoint(addr, out);
    m->interface = interface[2];
    m->ep_in = in[2];
    m->ep_out = out[2];
    m->used = m->pipe_in != 0 && m->pipe_out != 0;
    return m->used;
}

/* ---- 1つの命令 ---- */

/* 転送が終わったか。答えが来ないまま時間がたったら、やめさせる */
static bool finished(memory_t *m, uint8_t pipe)
{
    if (m->t.result == USB_BUSY && usb_host_now() - m->start_ms >= COMMAND_TIMEOUT_MS) {
        usb_host_abort(pipe);
    }
    return m->t.result != USB_BUSY;
}

/* 止まったエンドポイントを動くようにする */
static bool clear_halt(uint8_t addr, bool in)
{
    memory_t *m = &s_memory[addr];
    co_t *co = &m->clear_co;

    CO_BEGIN(co);
    USB_HOST_REQUEST(co, &m->control, addr, USB_RECIPIENT_ENDPOINT, USB_REQ_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_HALT,
                     in ? m->ep_in : m->ep_out, 0, NULL);
    usb_host_clear_toggle(in ? m->pipe_in : m->pipe_out);
    CO_END(co);
}

/* m->cbwの命令を送り、データをm->dataに受け取る。結果はm->okとm->got */
static bool run_command(uint8_t addr)
{
    memory_t *m = &s_memory[addr];
    co_t *co = &m->command_co;

    CO_BEGIN(co);
    m->ok = false;
    m->got = 0;
    m->start_ms = usb_host_now();
    usb_host_transfer(&m->t, m->pipe_out, &m->cbw, sizeof(m->cbw));
    CO_WAIT(co, finished(m, m->pipe_out));
    if (m->t.result != USB_OK) {
        goto recover;
    }

    if (m->cbw.length > 0) {
        usb_host_transfer(&m->t, m->pipe_in, m->data, m->cbw.length);
        CO_WAIT(co, finished(m, m->pipe_in));
        m->got = m->t.len;
        if (m->t.result == USB_STALL) {
            CO_WAIT(co, clear_halt(addr, true));        /* 送るデータがない。結果は、この後に届く */
        } else if (m->t.result != USB_OK) {
            goto recover;
        }
    }

    usb_host_transfer(&m->t, m->pipe_in, &m->csw, sizeof(m->csw));
    CO_WAIT(co, finished(m, m->pipe_in));
    if (m->t.result == USB_STALL) {
        CO_WAIT(co, clear_halt(addr, true));            /* 1回だけ、もう一度受け取る決まり */
        usb_host_transfer(&m->t, m->pipe_in, &m->csw, sizeof(m->csw));
        CO_WAIT(co, finished(m, m->pipe_in));
    }
    if (m->t.result == USB_OK && m->t.len == sizeof(m->csw) && m->csw.signature == CSW_SIGNATURE &&
        m->csw.tag == m->cbw.tag && m->csw.status <= 1) {
        m->ok = m->csw.status == 0;
        CO_RETURN(co);
    }

recover:
    /* 互いの段階が分からなくなった。命令を待つ状態まで戻す */
    USB_HOST_REQUEST(co, &m->control, addr, TO_INTERFACE, REQ_RESET, 0, m->interface, 0, NULL);
    CO_WAIT(co, clear_halt(addr, true));
    CO_WAIT(co, clear_halt(addr, false));
    CO_END(co);
}

static void prepare(memory_t *m, uint8_t code, void *data, uint32_t length)
{
    uint32_t tag = m->cbw.tag + 1;

    m->cbw = (cbw_t){ .signature = CBW_SIGNATURE, .tag = tag, .length = length,
                      .flags = length > 0 ? USB_DIR_IN : 0, .command_length = code < 0x20 ? 6 : 10, .command = { code } };
    if (code == SCSI_INQUIRY || code == SCSI_REQUEST_SENSE) {
        m->cbw.command[4] = (uint8_t)length;
    }
    m->data = data;
}

static void prepare_read(memory_t *m)
{
    prepare(m, SCSI_READ_10, m->buf, m->block_size);
    m->cbw.command[2] = (uint8_t)(m->block >> 24);
    m->cbw.command[3] = (uint8_t)(m->block >> 16);
    m->cbw.command[4] = (uint8_t)(m->block >> 8);
    m->cbw.command[5] = (uint8_t)m->block;
    m->cbw.command[8] = 1;
}

/* ---- 準備と、読み出し ---- */

static void read_finished(uint8_t addr, bool ok)
{
    s_memory[addr].reading = false;
    usb_host_app->on_memory_read(addr, ok);
}

static bool run(uint8_t addr)
{
    memory_t *m = &s_memory[addr];
    co_t *co = &m->co;

    CO_BEGIN(co);
    /* 中のディスクの数。1つだけの機器はSTALLで答えてもよい。どちらでも0番を使う */
    USB_HOST_REQUEST(co, &m->control, addr, USB_DIR_IN | TO_INTERFACE, REQ_GET_MAX_LUN, 0, m->interface, 1, m->reply);
    prepare(m, SCSI_INQUIRY, m->reply, 36);
    CO_WAIT(co, run_command(addr));

    for (m->tries = 0; m->tries < READY_TRIES; m->tries++) {
        prepare(m, SCSI_TEST_UNIT_READY, NULL, 0);
        CO_WAIT(co, run_command(addr));
        if (m->ok) {
            prepare(m, SCSI_READ_CAPACITY, m->reply, 8);
            CO_WAIT(co, run_command(addr));
            if (m->ok && m->got == 8) {
                break;
            }
        }
        prepare(m, SCSI_REQUEST_SENSE, m->reply, 18);   /* 理由を聞くと、次に進める機器がある */
        CO_WAIT(co, run_command(addr));
        m->start_ms = usb_host_now();
        CO_WAIT(co, usb_host_now() - m->start_ms >= RETRY_MS);
    }
    if (m->tries == READY_TRIES) {
        usb_host_app->on_unusable(USB_UNUSABLE_SILENT);
        CO_WAIT(co, false);                             /* 外れるまで、何もしない */
    }
    m->block_count = be32(m->reply) + 1;                /* 届くのは、最後のブロックの番号 */
    m->block_size = be32(m->reply + 4);
    m->ready = true;
    usb_host_app->on_memory(addr);

    for (;;) {
        CO_WAIT(co, m->reading);
        for (m->tries = 0; m->tries < READ_TRIES; m->tries++) {
            prepare_read(m);
            CO_WAIT(co, run_command(addr));
            if (m->ok && m->got == m->block_size) {
                break;
            }
            prepare(m, SCSI_REQUEST_SENSE, m->reply, 18);
            CO_WAIT(co, run_command(addr));
        }
        read_finished(addr, m->tries < READ_TRIES);
    }
    CO_END(co);
}

static void msc_poll(uint8_t addr)
{
    if (s_memory[addr].used) {
        (void)run(addr);
    }
}

static void msc_close(uint8_t addr)
{
    if (addr > USB_HOST_DEVICE_MAX) {
        return;
    }
    uint32_t key = usb_os_lock();
    bool reading = s_memory[addr].reading;

    s_memory[addr].used = false;
    s_memory[addr].ready = false;
    usb_os_unlock(key);
    if (reading) {
        read_finished(addr, false);
    }
}

const usb_host_class_t usb_host_msc_class = { .open = msc_open, .poll = msc_poll, .close = msc_close };

/* ---- アプリから呼ぶ ---- */

bool usb_host_msc_read(uint8_t addr, uint32_t block, void *buf)
{
    memory_t *m = &s_memory[addr];
    uint32_t key = usb_os_lock();
    bool ok = m->ready && !m->reading;

    if (ok) {
        m->block = block;
        m->buf = buf;
        m->reading = true;
        usb_os_notify(USB_EVENT_STATE);         /* 待っているタスクに、すぐ始めさせる */
    }
    usb_os_unlock(key);
    return ok;
}

bool usb_host_msc_size(uint8_t addr, uint32_t *block_count, uint32_t *block_size)
{
    const memory_t *m = &s_memory[addr];

    *block_count = m->block_count;
    *block_size = m->block_size;
    return m->ready;
}
