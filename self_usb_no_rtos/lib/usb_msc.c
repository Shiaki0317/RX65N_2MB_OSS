/* USBメモリ (MSC)。命令 (CBW) → データ → 結果 (CSW) の順に、1つずつ処理する。すべて割り込みの中で行う */
#include <string.h>
#include "usb_hw.h"
#include "usb_msc.h"
#include "usb_os.h"

#define REQ_RESET           0xFFu
#define REQ_GET_MAX_LUN     0xFEu

#define CBW_SIGNATURE       0x43425355u     /* "USBC" */
#define CSW_SIGNATURE       0x53425355u     /* "USBS" */
#define CSW_PASSED          0u
#define CSW_FAILED          1u              /* 理由は、次のREQUEST SENSEで答える */
#define CSW_PHASE_ERROR     2u              /* データの向きや量が、命令と食い違っている */

/* SCSI命令。多くのUSBメモリと同じ、最小限のもの */
#define SCSI_TEST_UNIT_READY        0x00u
#define SCSI_REQUEST_SENSE          0x03u
#define SCSI_INQUIRY                0x12u
#define SCSI_MODE_SENSE_6           0x1Au
#define SCSI_START_STOP             0x1Bu
#define SCSI_PREVENT_REMOVAL        0x1Eu
#define SCSI_READ_FORMAT_CAPACITY   0x23u
#define SCSI_READ_CAPACITY          0x25u
#define SCSI_READ_10                0x28u
#define SCSI_WRITE_10               0x2Au
#define SCSI_SYNCHRONIZE_CACHE      0x35u

/* 失敗の理由 */
#define SENSE_NONE          0x00u, 0x00u
#define SENSE_NO_DISK       0x02u, 0x3Au
#define SENSE_MEDIA_ERROR   0x03u, 0x11u
#define SENSE_BAD_COMMAND   0x05u, 0x20u
#define SENSE_BAD_ADDRESS   0x05u, 0x21u
#define SENSE_BAD_FIELD     0x05u, 0x24u
#define SENSE_CHANGED       0x06u, 0x28u    /* ディスクが入れ替わった */

/* PCから届く命令 (31バイト) と、返す結果 (13バイト)。どちらもリトルエンディアン */
typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint32_t tag;               /* 結果に同じ値を書いて、どの命令への答えかを示す */
    uint32_t length;            /* PCが用意したデータの長さ */
    uint8_t  flags;             /* 最上位が1ならPCへ送る */
    uint8_t  lun;
    uint8_t  command_length;
    uint8_t  command[16];       /* SCSI命令。中の数はビッグエンディアン */
} cbw_t;

typedef struct __attribute__((packed)) {
    uint32_t signature;
    uint32_t tag;
    uint32_t residue;           /* 予定の長さのうち、扱わなかった分 */
    uint8_t  status;
} csw_t;

_Static_assert(sizeof(cbw_t) == 31 && sizeof(csw_t) == 13, "CBW/CSW layout is wrong");

static const usb_msc_disk_t *s_disk;

static enum {
    WAIT_COMMAND,               /* 命令を待つ */
    SEND_DATA,                  /* PCへデータを送っている */
    RECEIVE_DATA,               /* PCからデータを受け取っている */
    SEND_STATUS,                /* 結果を送る */
    BROKEN,                     /* 命令の形が壊れていた。PCがリセットするまで何も受け付けない */
} s_step;

static volatile enum {
    DISK_READY,
    DISK_EJECTED,               /* ディスクなしとして答える */
    DISK_CHANGED,               /* 「入れ替わった」と1回伝えるとDISK_READYになる */
} s_medium;

static csw_t    s_csw;
static uint8_t  s_reply[36];    /* 短い返事 */
static bool     s_from_disk;    /* 送るデータは、s_replyではなくディスクにある */
static uint32_t s_block;        /* 読み書きを始めるブロック */
static uint32_t s_done;         /* 送った、または受け取った長さ */
static uint32_t s_length;       /* 送る、または受け取る長さ */
static bool     s_short;        /* PCの予定より短いので、最後に64バイトより短いパケットが要る */
static bool     s_discard;      /* 受け取るデータを使わずに捨てる */
static uint8_t  s_sense_key, s_sense_code;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* 余りは空白で埋める */
static void put_text(uint8_t *p, const char *text, size_t size)
{
    size_t len = strlen(text);

    memset(p, ' ', size);
    memcpy(p, text, len < size ? len : size);
}

/* ---- SCSI命令 ---- */

typedef enum { FAILED, NO_DATA, TO_PC, FROM_PC } result_t;

static result_t fail(uint8_t key, uint8_t code)
{
    s_sense_key = key;
    s_sense_code = code;
    return FAILED;
}

static result_t reply(uint32_t len)
{
    s_length = len;
    return TO_PC;
}

static result_t read_write(const uint8_t *c, result_t direction)
{
    uint32_t block = be32(c + 2), count = (uint32_t)c[7] << 8 | c[8];

    if (block > s_disk->block_count || count > s_disk->block_count - block) {
        return fail(SENSE_BAD_ADDRESS);
    }
    s_from_disk = true;
    s_block = block;
    s_length = count * USB_MSC_BLOCK_SIZE;
    return count == 0 ? NO_DATA : direction;
}

static bool needs_disk(uint8_t command)
{
    return command == SCSI_TEST_UNIT_READY || command == SCSI_READ_CAPACITY || command == SCSI_READ_10 ||
           command == SCSI_WRITE_10;
}

static result_t run_command(const uint8_t *c)
{
    memset(s_reply, 0, sizeof(s_reply));
    s_from_disk = false;
    s_length = 0;
    if (needs_disk(c[0])) {
        if (s_medium == DISK_EJECTED) {
            return fail(SENSE_NO_DISK);
        }
        if (s_medium == DISK_CHANGED) {
            s_medium = DISK_READY;
            return fail(SENSE_CHANGED);
        }
    }
    switch (c[0]) {
    case SCSI_TEST_UNIT_READY:              /* 使えるか。PCが定期的に聞いてくる */
    case SCSI_PREVENT_REMOVAL:              /* 取り出しの禁止。鍵はないので、聞くだけ */
    case SCSI_SYNCHRONIZE_CACHE:            /* 書き残しはない */
        return NO_DATA;
    case SCSI_REQUEST_SENSE:                /* 前の失敗の理由 */
        s_reply[0] = 0x70;
        s_reply[2] = s_sense_key;
        s_reply[7] = 10;
        s_reply[12] = s_sense_code;
        (void)fail(SENSE_NONE);
        return reply(18);
    case SCSI_INQUIRY:                      /* どんな装置か */
        if (c[1] & 1u) {
            return fail(SENSE_BAD_FIELD);   /* 追加の情報は持たない */
        }
        s_reply[1] = 0x80;                  /* ディスクを取り出せる */
        s_reply[2] = 4;
        s_reply[3] = 2;
        s_reply[4] = sizeof(s_reply) - 5;
        put_text(s_reply + 8, s_disk->vendor, 8);
        put_text(s_reply + 16, s_disk->product, 16);
        put_text(s_reply + 32, s_disk->revision, 4);
        return reply(36);
    case SCSI_MODE_SENSE_6:                 /* 書き込み禁止ではない */
        s_reply[0] = 3;
        return reply(4);
    case SCSI_START_STOP:
        if ((c[4] & 3u) == 2u && s_medium != DISK_EJECTED) {
            s_medium = DISK_EJECTED;
        } else if ((c[4] & 3u) == 3u && s_medium == DISK_EJECTED) {
            s_medium = DISK_CHANGED;
        }
        return NO_DATA;
    case SCSI_READ_FORMAT_CAPACITY:
        s_reply[3] = 8;
        put_be32(s_reply + 4, s_disk->block_count);
        put_be32(s_reply + 8, USB_MSC_BLOCK_SIZE);
        s_reply[8] = s_medium == DISK_EJECTED ? 3 : 2;
        return reply(12);
    case SCSI_READ_CAPACITY:                /* 最後のブロックの番号と、1ブロックの長さ */
        put_be32(s_reply, s_disk->block_count - 1);
        put_be32(s_reply + 4, USB_MSC_BLOCK_SIZE);
        return reply(8);
    case SCSI_READ_10:
        return read_write(c, TO_PC);
    case SCSI_WRITE_10:
        return read_write(c, FROM_PC);
    default:
        return fail(SENSE_BAD_COMMAND);
    }
}

/* ---- 命令、データ、結果の受け渡し ---- */

/* 送るデータがないことは、INを止めて伝える。結果は、PCが停止を解いた後に送る。
 * 届くデータは、受け取って捨てる。先頭のパケットはもう回路に届いていて、次の命令と区別できなくなるため */
static void refuse_data(const cbw_t *cbw, uint8_t status)
{
    s_csw.status = status;
    s_step = SEND_STATUS;
    if (cbw->length > 0 && (cbw->flags & USB_DIR_IN)) {
        usb_hw_ep_stall(USB_MSC_EP_IN);
    } else if (cbw->length > 0) {
        s_discard = true;
        s_length = cbw->length;
        s_step = RECEIVE_DATA;
    }
}

static void start(const cbw_t *cbw)
{
    const bool to_pc = (cbw->flags & USB_DIR_IN) != 0;
    result_t result = cbw->lun == 0 ? run_command(cbw->command) : fail(SENSE_BAD_FIELD);

    s_csw.signature = CSW_SIGNATURE;
    s_csw.tag = cbw->tag;
    s_csw.residue = cbw->length;
    s_csw.status = CSW_PASSED;
    s_done = 0;
    s_discard = false;
    if (result == FAILED) {
        refuse_data(cbw, CSW_FAILED);
    } else if (result == NO_DATA) {
        refuse_data(cbw, CSW_PASSED);
    } else if (cbw->length == 0 || to_pc != (result == TO_PC) ||
               (s_from_disk && s_length > cbw->length) || (result == FROM_PC && s_length != cbw->length)) {
        refuse_data(cbw, CSW_PHASE_ERROR);
    } else {
        if (s_length > cbw->length) {
            s_length = cbw->length;         /* 短い返事は、求められた長さまで */
        }
        s_short = s_length < cbw->length;
        s_step = result == TO_PC ? SEND_DATA : RECEIVE_DATA;
    }
}

static bool receive_command(void)
{
    uint8_t packet[USB_BULK_SIZE];
    int n = usb_hw_ep_read(USB_MSC_EP_OUT, packet, sizeof(packet));

    if (n < 0) {
        return false;
    }
    cbw_t cbw;
    memcpy(&cbw, packet, sizeof(cbw));
    if (n != (int)sizeof(cbw) || cbw.signature != CBW_SIGNATURE) {
        usb_hw_ep_stall(USB_MSC_EP_IN);
        usb_hw_ep_stall(USB_MSC_EP_OUT);
        s_step = BROKEN;
        return false;
    }
    start(&cbw);
    return true;
}

static bool send_data(void)
{
    uint8_t packet[USB_BULK_SIZE];
    uint32_t n = s_length - s_done < sizeof(packet) ? s_length - s_done : sizeof(packet);

    if (n == 0 && !s_short) {
        s_step = SEND_STATUS;
        return true;
    }
    if (!s_from_disk) {
        memcpy(packet, s_reply + s_done, n);
    } else if (n > 0 && !s_disk->read(s_block + s_done / USB_MSC_BLOCK_SIZE, s_done % USB_MSC_BLOCK_SIZE, packet, n)) {
        (void)fail(SENSE_MEDIA_ERROR);
        usb_hw_ep_stall(USB_MSC_EP_IN);
        s_csw.status = CSW_FAILED;
        s_step = SEND_STATUS;
        return true;
    }
    if (!usb_hw_ep_write(USB_MSC_EP_IN, packet, n)) {
        return false;
    }
    s_done += n;
    s_csw.residue -= n;
    if (n < sizeof(packet)) {
        s_short = false;                    /* 短いパケットで、PCは「ここまで」と分かる */
    }
    return true;
}

static bool receive_data(void)
{
    uint8_t packet[USB_BULK_SIZE];
    int got = usb_hw_ep_read(USB_MSC_EP_OUT, packet, sizeof(packet));

    if (got < 0) {
        return false;
    }
    uint32_t n = (uint32_t)got < s_length - s_done ? (uint32_t)got : s_length - s_done;
    /* 書けなくても最後まで受け取り、結果で失敗を伝える */
    if (n > 0 && !s_discard &&
        !s_disk->write(s_block + s_done / USB_MSC_BLOCK_SIZE, s_done % USB_MSC_BLOCK_SIZE, packet, n)) {
        (void)fail(SENSE_MEDIA_ERROR);
        s_csw.status = CSW_FAILED;
    }
    s_done += n;
    if (!s_discard) {
        s_csw.residue -= n;
    }
    if (s_done == s_length) {
        s_step = SEND_STATUS;
    }
    return true;
}

static bool send_status(void)
{
    if (!usb_hw_ep_write(USB_MSC_EP_IN, &s_csw, sizeof(s_csw))) {
        return false;
    }
    s_step = WAIT_COMMAND;
    return true;
}

/* 回路が待たせるまで、先へ進める */
static void pump(void)
{
    bool moved = true;

    while (moved) {
        switch (s_step) {
        case WAIT_COMMAND: moved = receive_command(); break;
        case SEND_DATA:    moved = send_data(); break;
        case RECEIVE_DATA: moved = receive_data(); break;
        case SEND_STATUS:  moved = send_status(); break;
        default:
            usb_hw_ep_stall(USB_MSC_EP_IN);     /* リセットされるまで、解かれても止め直す */
            usb_hw_ep_stall(USB_MSC_EP_OUT);
            moved = false;
            break;
        }
    }
}

/* ---- usb_device.cから呼ばれる (割り込みの中) ---- */

static void on_configured(bool configured)
{
    (void)configured;
    s_step = WAIT_COMMAND;
    s_medium = DISK_READY;
    (void)fail(SENSE_NONE);
}

static bool on_setup(const usb_setup_t *setup)
{
    static uint8_t max_lun;                 /* ディスクは1つ (0番だけ) */

    if ((setup->bmRequestType & USB_REQ_TYPE_MASK) != USB_REQ_TYPE_CLASS) {
        return false;
    }
    switch (setup->bRequest) {
    case REQ_RESET:                         /* 途中の命令をやめる。PCは続けて、両方の停止を解く */
        s_step = WAIT_COMMAND;
        usb_hw_ep_flush(USB_MSC_EP_IN);
        usb_hw_ep_flush(USB_MSC_EP_OUT);
        usb_device_ack();
        return true;
    case REQ_GET_MAX_LUN:
        usb_device_reply(setup, &max_lun, 1);
        return true;
    default:
        return false;
    }
}

static bool on_ep0_received(const usb_setup_t *setup)
{
    (void)setup;
    return false;
}

static void on_endpoint(uint8_t ep)
{
    (void)ep;
    pump();
}

const usb_class_t usb_msc_class = {
    .on_configured   = on_configured,
    .on_setup        = on_setup,
    .on_ep0_received = on_ep0_received,
    .on_endpoint     = on_endpoint,
};

/* ---- アプリから呼ぶ ---- */

void usb_msc_init(const usb_msc_disk_t *disk)
{
    s_disk = disk;
}

bool usb_msc_is_ejected(void)
{
    return s_medium == DISK_EJECTED;
}

void usb_msc_load(void)
{
    uint32_t key = usb_os_lock();

    if (s_medium == DISK_EJECTED) {
        s_medium = DISK_CHANGED;
    }
    usb_os_unlock(key);
}
