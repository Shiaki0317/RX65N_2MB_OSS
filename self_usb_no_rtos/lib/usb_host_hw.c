/* RX65NのUSB0 (ホスト、フルスピードとロースピード) のドライバ
 *
 * J16を2-3にすると、P16は電源スイッチIC (MIC2025-1) のENにつながる。Highで5Vが出る。
 * 電流が多すぎるとICのFLGがLowになり、P14で分かる。
 */
#include "iodefine.h"
#include "usb_host_hw.h"
#include "usb_os.h"

/* ---- レジスタの値 ---- */
#define INT0_BEMP       0x0400u         /* INTSTS0/INTENB0: 送り終えた */
#define INT0_NRDY       0x0200u         /* 機器が答えない、またはSTALLと答えた */
#define INT0_BRDY       0x0100u         /* 受け取った */
#define INT1_DTCH       0x1000u         /* INTSTS1/INTENB1: 抜けた */
#define INT1_ATTCH      0x0800u         /* つながった */
#define INT1_EOFERR     0x0040u         /* 通信の異常でバスを止めた */
#define INT1_SIGN       0x0020u         /* 要求 (SETUP) に機器が答えない */
#define INT1_SACK       0x0010u         /* 要求を機器が受け取った */
#define INT1_ALWAYS     (INT1_SIGN | INT1_SACK)

#define DVST_USBRST     0x0040u         /* DVSTCTR0: リセットの信号を出す */
#define DVST_UACT       0x0010u         /* バスを動かす (1msごとの合図を出す) */
#define DVST_RHST       0x0007u         /* 1=ロースピード, 2=フルスピード */

#define PID_NAK         0u              /* 止まっている */
#define PID_BUF         1u              /* 送受信する */
#define PID_STALL       2u              /* 機器がSTALLと答えた */
#define CTR_PBUSY       0x0020u
#define CTR_SQSET       0x0080u         /* 次のパケットをDATA1にする */
#define CTR_SQCLR       0x0100u         /* 次のパケットをDATA0にする */
#define CTR_ACLRM       0x0200u
#define CTR_SUREQCLR    0x0800u
#define CTR_SUREQ       0x4000u         /* DCPCTR: 要求を送る */

#define FIFO_16BIT      0x0400u         /* FIFOSEL.MBW */
#define FIFO_ISEL       0x0020u         /* CFIFOSEL: 送信側を選ぶ */
#define FIFO_CURPIPE    0x000Fu
#define FIFO_BVAL       0x8000u         /* FIFOCTR: 書き終えた */
#define FIFO_BCLR       0x4000u         /* FIFOCTR: 捨てる */
#define FIFO_FRDY       0x2000u         /* FIFOCTR: 読み書きできる */
#define FIFO_LENGTH     0x01FFu

#define CFG_BULK        0x4000u
#define CFG_INTERRUPT   0x8000u
#define CFG_SHTNAK      0x0080u         /* 短いパケットが届いたら止める */
#define CFG_SEND        0x0010u         /* ホスト→機器 */

#define SLI_USB0_USBI0  62u             /* USB0割り込みの要因番号 */
#define PIPE_COUNT      10u             /* 0=コントロール, 1-5=バルク, 6-9=インタラプト */
#define PIPE_MASK       0x03FFu
#define SPIN_LIMIT      1000u           /* 回路の反応待ちの上限。通常は数回で終わる */

/* 0を書いた所だけが消えるレジスタ (BRDYSTSなど) で、1つのパイプの分を消す値 */
#define CLEAR_PIPE(pipe)    (uint16_t)(PIPE_MASK & ~(1u << (pipe)))

/* パイプごとの、途中の転送。tがNULLなら転送していない */
typedef struct {
    usb_transfer_t *t;
    uint8_t        *buf;
    size_t          left;
    size_t          done;
    uint8_t         addr;               /* 0なら、パイプは空いている (コントロールを除く) */
    uint8_t         size;               /* 1パケットの最大の長さ */
    bool            in;                 /* 機器→ホスト */
} pipe_t;

static pipe_t s_pipe[PIPE_COUNT];
static enum { STAGE_NONE, STAGE_SETUP, STAGE_DATA, STAGE_STATUS_IN, STAGE_STATUS_OUT } s_stage;
static bool s_attached;
static bool s_resetting;

/* ---- FIFOの読み書き ---- */

static void fifo_read(volatile void *port, uint8_t *buf, size_t len)
{
    volatile uint16_t *fifo16 = port;

    for (; len >= 2; len -= 2) {
        uint16_t v = *fifo16;
        *buf++ = (uint8_t)v;
        *buf++ = (uint8_t)(v >> 8);
    }
    if (len) {
        *buf = (uint8_t)*fifo16;        /* 最後の1バイト。上位は無効 */
    }
}

static void fifo_write(volatile void *port, const uint8_t *data, size_t len)
{
    volatile uint16_t *fifo16 = port;

    for (; len >= 2; len -= 2) {
        *fifo16 = (uint16_t)(data[0] | data[1] << 8);
        data += 2;
    }
    if (len) {
        *(volatile uint8_t *)port = *data;      /* 最後の1バイトは、8ビットで書く */
    }
}

static bool wait_set(volatile uint16_t *reg, uint16_t mask, uint16_t want)
{
    for (unsigned i = 0; i < SPIN_LIMIT; i++) {
        if ((*reg & mask) == want) {
            return true;
        }
    }
    return false;
}

/* ---- パイプ ---- */

static volatile uint16_t *pipe_ctr(unsigned pipe)
{
    return pipe == 0 ? &USB0.DCPCTR.WORD
                     : (volatile uint16_t *)&USB0.PIPE1CTR + (pipe - 1);    /* PIPE1CTR-PIPE9CTRは連続している */
}

static bool d0fifo_select(unsigned pipe)
{
    USB0.D0FIFOSEL.WORD = (uint16_t)(FIFO_16BIT | pipe);
    return wait_set(&USB0.D0FIFOSEL.WORD, FIFO_CURPIPE, (uint16_t)pipe);
}

static bool cfifo_select(uint16_t isel)
{
    USB0.CFIFOSEL.WORD = FIFO_16BIT | isel;
    return wait_set(&USB0.CFIFOSEL.WORD, FIFO_ISEL | FIFO_CURPIPE, isel);
}

/* 送受信を止め、設定を変えられる状態にする */
static void pipe_stop(unsigned pipe)
{
    volatile uint16_t *ctr = pipe_ctr(pipe);

    if (*ctr & PID_STALL) {
        *ctr = PID_STALL;               /* 11bからは、10bを経て00bにする決まり */
    }
    *ctr = PID_NAK;
    (void)wait_set(ctr, CTR_PBUSY, 0);
}

/* 止めたパイプに、SQCLR (順番を戻す) とACLRM (バッファを空にする) を行う */
static void pipe_clear(unsigned pipe, uint16_t what)
{
    volatile uint16_t *ctr = pipe_ctr(pipe);

    *ctr = what;
    for (volatile unsigned i = 0; i < 32; i++) { }      /* ACLRMは100ns以上1にしておく */
    *ctr = PID_NAK;
    USB0.BRDYSTS.WORD = CLEAR_PIPE(pipe);
    USB0.NRDYSTS.WORD = CLEAR_PIPE(pipe);
    USB0.BEMPSTS.WORD = CLEAR_PIPE(pipe);
}

static void finish(unsigned pipe, usb_result_t result)
{
    pipe_t *p = &s_pipe[pipe];
    usb_transfer_t *t = p->t;

    if (t != NULL) {
        p->t = NULL;
        t->len = p->done;
        t->result = result;
        usb_os_notify(USB_EVENT_STATE);
    }
}

static void begin(unsigned pipe, usb_transfer_t *t, void *buf, size_t len)
{
    pipe_t *p = &s_pipe[pipe];

    t->len = 0;
    t->result = USB_BUSY;
    p->buf = buf;
    p->left = len;
    p->done = 0;
    p->t = t;
}

/* 届いた1パケットを取り出す。続きがあればtrue。PIDは、読む前にNAKにしておく (読むと次が届くため) */
static bool take_packet(pipe_t *p, volatile void *fifo, volatile uint16_t *fifoctr)
{
    if (!wait_set(fifoctr, FIFO_FRDY, FIFO_FRDY)) {
        return false;
    }
    size_t len = *fifoctr & FIFO_LENGTH;
    size_t n = len < p->left ? len : p->left;

    fifo_read(fifo, p->buf, n);
    if (n < len || len == 0) {
        *fifoctr = FIFO_BCLR;           /* 長さ0か、入りきらない分。残りを捨てる */
    }
    p->buf += n;
    p->left -= n;
    p->done += n;
    return len == p->size && p->left > 0;
}

/* 送るデータの続きを1パケット分、FIFOに入れる */
static void put_packet(unsigned pipe)
{
    pipe_t *p = &s_pipe[pipe];
    size_t n = p->left < p->size ? p->left : p->size;

    if (d0fifo_select(pipe) && wait_set(&USB0.D0FIFOCTR.WORD, FIFO_FRDY, FIFO_FRDY)) {
        fifo_write(&USB0.D0FIFO, p->buf, n);
        if (n < p->size) {
            USB0.D0FIFOCTR.WORD = FIFO_BVAL;
        }
        p->buf += n;
        p->left -= n;
        p->done += n;
    }
    (void)d0fifo_select(0);
}

uint8_t usb_host_hw_open(uint8_t addr, uint8_t ep, uint8_t type, uint16_t size, uint8_t interval_ms)
{
    const bool bulk = type == USB_EP_BULK;
    const unsigned last = bulk ? 5 : 9;
    unsigned pipe = bulk ? 1 : 6;
    uint16_t interval = 0;

    if ((!bulk && type != USB_EP_INTERRUPT) || size == 0 || size > 64) {
        return 0;                       /* アイソクロナスには対応しない */
    }
    while (pipe <= last && s_pipe[pipe].addr != 0) {
        pipe++;
    }
    if (pipe > last) {
        return 0;
    }
    while (interval < 7 && (2u << interval) <= interval_ms) {
        interval++;                     /* 回路は2のべき乗 (ms) の間隔だけを使える。短い方に丸める */
    }
    pipe_stop(pipe);
    USB0.PIPESEL.WORD = (uint16_t)pipe;
    USB0.PIPECFG.WORD = (uint16_t)((bulk ? CFG_BULK | CFG_SHTNAK : CFG_INTERRUPT) |
                                   ((ep & USB_DIR_IN) ? 0 : CFG_SEND) | (ep & 0x0F));
    USB0.PIPEMAXP.WORD = (uint16_t)(addr << 12 | size);
    if (!bulk) {
        USB0.PIPEPERI.WORD = interval;
    }
    USB0.PIPESEL.WORD = 0;
    pipe_clear(pipe, CTR_SQCLR | CTR_ACLRM);

    s_pipe[pipe] = (pipe_t){ .addr = addr, .size = (uint8_t)size, .in = (ep & USB_DIR_IN) != 0 };
    USB0.NRDYENB.WORD |= (uint16_t)(1u << pipe);
    if (ep & USB_DIR_IN) {
        USB0.BRDYENB.WORD |= (uint16_t)(1u << pipe);
    } else {
        USB0.BEMPENB.WORD |= (uint16_t)(1u << pipe);
    }
    return (uint8_t)pipe;
}

static void pipe_close(unsigned pipe)
{
    USB0.BRDYENB.WORD &= CLEAR_PIPE(pipe);
    USB0.NRDYENB.WORD &= CLEAR_PIPE(pipe);
    USB0.BEMPENB.WORD &= CLEAR_PIPE(pipe);
    usb_host_hw_abort((uint8_t)pipe, USB_GONE);
    USB0.PIPESEL.WORD = (uint16_t)pipe;
    USB0.PIPECFG.WORD = 0;
    USB0.PIPESEL.WORD = 0;
    s_pipe[pipe].addr = 0;
}

void usb_host_hw_close(uint8_t addr)
{
    for (unsigned i = 1; i < PIPE_COUNT; i++) {
        if (s_pipe[i].addr == addr && addr != 0) {
            pipe_close(i);
        }
    }
    if (s_pipe[0].addr == addr) {
        usb_host_hw_control_abort(USB_GONE);
    }
}

void usb_host_hw_start(usb_transfer_t *t, uint8_t pipe, void *buf, size_t len)
{
    begin(pipe, t, buf, len);
    if (pipe == 0 || s_pipe[pipe].addr == 0) {
        finish(pipe, USB_GONE);
        return;
    }
    if (!s_pipe[pipe].in) {
        put_packet(pipe);
    }
    *pipe_ctr(pipe) = PID_BUF;
}

void usb_host_hw_abort(uint8_t pipe, usb_result_t result)
{
    pipe_stop(pipe);
    pipe_clear(pipe, CTR_ACLRM);
    finish(pipe, result);
}

void usb_host_hw_clear_toggle(uint8_t pipe)
{
    pipe_stop(pipe);
    pipe_clear(pipe, CTR_SQCLR | CTR_ACLRM);
}

static void pipe_received(unsigned pipe)
{
    pipe_t *p = &s_pipe[pipe];

    *pipe_ctr(pipe) = PID_NAK;
    bool more = d0fifo_select(pipe) && take_packet(p, &USB0.D0FIFO, &USB0.D0FIFOCTR.WORD);
    (void)d0fifo_select(0);
    if (more) {
        *pipe_ctr(pipe) = PID_BUF;
    } else {
        finish(pipe, USB_OK);
    }
}

static void pipe_sent(unsigned pipe)
{
    if (s_pipe[pipe].left > 0) {
        put_packet(pipe);
    } else {
        *pipe_ctr(pipe) = PID_NAK;
        finish(pipe, USB_OK);
    }
}

/* 3回続けて答えがない (PID=NAK) か、STALLと答えた (PID=1xb) */
static void pipe_failed(unsigned pipe)
{
    uint16_t pid = *pipe_ctr(pipe) & 3u;

    if (pid == PID_BUF) {
        return;
    }
    pipe_stop(pipe);
    if (pipe == 0) {
        s_stage = STAGE_NONE;
    }
    finish(pipe, (pid & PID_STALL) ? USB_STALL : USB_ERROR);
}

/* ---- コントロール転送: 要求 (SETUP) → データ → 完了の確認 (STATUS) ---- */

void usb_host_hw_control(usb_transfer_t *t, uint8_t addr, uint8_t ep0_size, const usb_setup_t *setup, void *buf)
{
    usb_host_hw_control_abort(USB_ERROR);           /* 前の残りがあれば片付ける */
    begin(0, t, buf, setup->wLength);
    s_pipe[0].addr = addr;
    s_pipe[0].size = ep0_size;
    s_pipe[0].in = (setup->bmRequestType & USB_DIR_IN) != 0;
    if (!s_attached) {
        finish(0, USB_GONE);
        return;
    }
    s_stage = STAGE_SETUP;
    USB0.DCPMAXP.WORD = (uint16_t)(addr << 12 | ep0_size);
    USB0.DCPCFG.WORD = CFG_SHTNAK;
    USB0.USBREQ.WORD = (uint16_t)(setup->bmRequestType | setup->bRequest << 8);
    USB0.USBVAL = setup->wValue;
    USB0.USBINDX = setup->wIndex;
    USB0.USBLENG = setup->wLength;
    USB0.DCPCTR.WORD = CTR_SUREQ;
}

void usb_host_hw_control_abort(usb_result_t result)
{
    if (USB0.DCPCTR.WORD & CTR_SUREQ) {
        USB0.DCPCTR.WORD = CTR_SUREQCLR;
    }
    pipe_stop(0);
    if (cfifo_select(0)) {
        USB0.CFIFOCTR.WORD = FIFO_BCLR;
    }
    USB0.BRDYSTS.WORD = CLEAR_PIPE(0);
    USB0.NRDYSTS.WORD = CLEAR_PIPE(0);
    USB0.BEMPSTS.WORD = CLEAR_PIPE(0);
    s_stage = STAGE_NONE;
    finish(0, result);
}

/* 完了の確認は、データと逆の向きの、長さ0のパケット */
static void control_status(void)
{
    pipe_stop(0);
    if (s_pipe[0].in) {
        s_stage = STAGE_STATUS_OUT;
        USB0.DCPCFG.WORD = CFG_SHTNAK | CFG_SEND;
        (void)cfifo_select(FIFO_ISEL);
        (void)wait_set(&USB0.CFIFOCTR.WORD, FIFO_FRDY, FIFO_FRDY);
        USB0.BEMPSTS.WORD = CLEAR_PIPE(0);
        USB0.CFIFOCTR.WORD = FIFO_BVAL;
    } else {
        s_stage = STAGE_STATUS_IN;
        USB0.DCPCFG.WORD = CFG_SHTNAK;
        (void)cfifo_select(0);
    }
    USB0.DCPCTR.WORD = CTR_SQSET;
    USB0.DCPCTR.WORD = PID_BUF;
}

/* 機器が要求を受け取った */
static void control_accepted(void)
{
    if (s_stage != STAGE_SETUP) {
        return;
    }
    if (s_pipe[0].left > 0 && s_pipe[0].in) {
        s_stage = STAGE_DATA;
        (void)cfifo_select(0);
        USB0.DCPCTR.WORD = CTR_SQSET;               /* データはDATA1から始まる */
        USB0.DCPCTR.WORD = PID_BUF;
    } else {
        s_pipe[0].in = false;
        control_status();
    }
}

static void control_received(void)
{
    USB0.DCPCTR.WORD = PID_NAK;
    if (s_stage == STAGE_DATA) {
        if (cfifo_select(0) && take_packet(&s_pipe[0], &USB0.CFIFO, &USB0.CFIFOCTR.WORD)) {
            USB0.DCPCTR.WORD = PID_BUF;
        } else {
            control_status();
        }
    } else if (s_stage == STAGE_STATUS_IN) {
        USB0.CFIFOCTR.WORD = FIFO_BCLR;
        s_stage = STAGE_NONE;
        finish(0, USB_OK);
    }
}

static void control_sent(void)
{
    if (s_stage == STAGE_STATUS_OUT) {
        USB0.DCPCTR.WORD = PID_NAK;
        s_stage = STAGE_NONE;
        finish(0, USB_OK);
    }
}

/* ---- 接続 ---- */

void usb_host_hw_detach(void)
{
    s_attached = false;
    s_resetting = false;
    USB0.DVSTCTR0.WORD &= (uint16_t)~(DVST_UACT | DVST_USBRST);
    usb_host_hw_control_abort(USB_GONE);
    for (unsigned i = 1; i < PIPE_COUNT; i++) {
        if (s_pipe[i].addr != 0) {
            pipe_close(i);
        }
    }
    USB0.INTSTS1.WORD = (uint16_t)~(INT1_ATTCH | INT1_DTCH | INT1_EOFERR);
    USB0.INTENB1.WORD = INT1_ALWAYS | INT1_ATTCH;
    usb_host_on_port(false);
}

static void attached(void)
{
    s_attached = true;
    USB0.DVSTCTR0.WORD |= DVST_UACT;
    USB0.INTSTS1.WORD = (uint16_t)~INT1_DTCH;
    USB0.INTENB1.WORD = INT1_ALWAYS | INT1_DTCH;    /* 以降は、抜けるのを見張る */
    usb_host_on_port(true);
}

void usb_host_hw_reset(bool on)
{
    uint16_t v = USB0.DVSTCTR0.WORD & (uint16_t)~(DVST_UACT | DVST_USBRST);

    if (!s_attached) {
        return;
    }
    s_resetting = on;
    USB0.DVSTCTR0.WORD = v | (on ? DVST_USBRST : DVST_UACT);
}

usb_speed_t usb_host_hw_speed(void)
{
    switch (USB0.DVSTCTR0.WORD & DVST_RHST) {
    case 1:  return USB_SPEED_LOW;
    case 2:  return USB_SPEED_FULL;
    default: return USB_SPEED_NONE;
    }
}

/* 通信の異常 (EOFERR) が起きると、回路はUACTを0にしてバスを止める */
bool usb_host_hw_stopped(void)
{
    return s_attached && !s_resetting && !(USB0.DVSTCTR0.WORD & DVST_UACT);
}

void usb_host_hw_set_speed(uint8_t addr, usb_speed_t speed)
{
    volatile uint16_t *devadd = (volatile uint16_t *)&USB0.DEVADD0 + addr;      /* DEVADD0-5は連続している */

    *devadd = speed == USB_SPEED_LOW ? 0x0040 : 0x0080;
}

void usb_host_hw_low_speed(bool use)
{
    USB0.SOFCFG.BIT.TRNENSEL = use;
}

void usb_host_hw_vbus(bool on)
{
    PORT1.PODR.BIT.B6 = on ? 1 : 0;
}

bool usb_host_hw_overcurrent(void)
{
    return PORT1.PIDR.BIT.B4 == 0;
}

/* ---- 割り込み ---- */

static void pipe_events(void)
{
    /* 1を書いた所は変わらない。見つけた分だけを消す */
    uint16_t brdy = USB0.BRDYSTS.WORD & USB0.BRDYENB.WORD;
    USB0.BRDYSTS.WORD = (uint16_t)(PIPE_MASK & ~brdy);
    uint16_t nrdy = USB0.NRDYSTS.WORD & USB0.NRDYENB.WORD;
    USB0.NRDYSTS.WORD = (uint16_t)(PIPE_MASK & ~nrdy);
    uint16_t bemp = USB0.BEMPSTS.WORD & USB0.BEMPENB.WORD;
    USB0.BEMPSTS.WORD = (uint16_t)(PIPE_MASK & ~bemp);

    if (brdy & 1u) {
        control_received();
    }
    if (bemp & 1u) {
        control_sent();
    }
    if (nrdy & 1u) {
        pipe_failed(0);
    }
    for (unsigned i = 1; i < PIPE_COUNT; i++) {
        if (s_pipe[i].t == NULL) {
            continue;
        }
        if (brdy >> i & 1u) {
            pipe_received(i);
        } else if (nrdy >> i & 1u) {
            pipe_failed(i);
        } else if (bemp >> i & 1u) {
            pipe_sent(i);
        }
    }
}

void __attribute__((interrupt)) usb0_usbi0_isr(void)
{
    /* 処理の間に次の出来事が起きることがあるので、なくなるまで繰り返す */
    for (;;) {
        uint16_t sts1 = USB0.INTSTS1.WORD & USB0.INTENB1.WORD;
        uint16_t sts0 = USB0.INTSTS0.WORD & (INT0_BEMP | INT0_NRDY | INT0_BRDY);

        if (sts1 == 0 && sts0 == 0) {
            break;
        }
        USB0.INTSTS1.WORD = (uint16_t)~sts1;
        if (sts1 & INT1_SACK) {
            control_accepted();
        }
        if ((sts1 & INT1_SIGN) && s_stage == STAGE_SETUP) {
            s_stage = STAGE_NONE;
            finish(0, USB_ERROR);
        }
        if (sts0 != 0) {
            pipe_events();
        }
        if (sts1 & INT1_DTCH) {
            usb_host_hw_detach();
        } else if (sts1 & INT1_ATTCH) {
            attached();
        }
    }
}

bool usb_host_hw_init(void)
{
    /* J16が1-2 (デバイス用) でUSB0_2がPCにつながっていると、P16はHighになる。2-3なら基板の抵抗でLow */
    if (PORT1.PIDR.BIT.B6 != 0) {
        return false;
    }

    SYSTEM.PRCR.WORD = 0xA503;          /* クロック・モジュールストップの保護解除 */
    SYSTEM.SCKCR2.WORD = 0x0041;        /* USBクロック = PLL 240MHz / 5 = 48MHz */
    (void)SYSTEM.SCKCR2.WORD;
    MSTP(USB0) = 0;                     /* USB0に動作クロックを供給 */
    (void)MSTP(USB0);
    SYSTEM.PRCR.WORD = 0xA500;

    /* 過電流のときに自分で止めるため、P16とP14は普通のポートとして使う。P14はリセット後の入力のまま */
    PORT1.PODR.BIT.B6 = 0;
    PORT1.PDR.BIT.B6 = 1;

    USB0.SYSCFG.BIT.SCKE = 1;
    (void)wait_set(&USB0.SYSCFG.WORD, 0x0400, 0x0400);
    USB0.SYSCFG.BIT.DCFM = 1;           /* ホストとして使う */
    USB0.SYSCFG.BIT.DPRPU = 0;
    USB0.SYSCFG.BIT.DRPD = 1;           /* D+とD-を引き下げると、機器がつながったことが分かる */
    USB0.SYSCFG.BIT.USBE = 1;
    USB0.PHYSLEW.LONG = 0x5;
    USB.DPUSR0R.BIT.FIXPHY0 = 0;

    USB0.BRDYENB.WORD = 1;              /* コントロール転送。ほかのパイプは、開くときに許可する */
    USB0.NRDYENB.WORD = 1;
    USB0.BEMPENB.WORD = 1;
    USB0.INTENB0.WORD = INT0_BEMP | INT0_NRDY | INT0_BRDY;
    USB0.INTENB1.WORD = INT1_ALWAYS | INT1_ATTCH;

    ICU.SLIBR185.BYTE = SLI_USB0_USBI0; /* USB0割り込みをベクタ185に割り当て */
    IPR(PERIB, INTB185) = USB_OS_INTERRUPT_PRIORITY;
    IR(PERIB, INTB185) = 0;
    IEN(PERIB, INTB185) = 1;
    return true;
}
