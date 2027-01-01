/* RX65NのUSB0 (フルスピード、デバイス) のドライバ */
#include "iodefine.h"
#include "usb_hw.h"
#include "usb_os.h"

/* ---- レジスタの値 ---- */
#define INT_VBINT       0x8000u         /* INTSTS0/INTENB0で共通の位置 */
#define INT_RESM        0x4000u
#define INT_DVST        0x1000u
#define INT_CTRT        0x0800u
#define INT_BEMP        0x0400u
#define INT_BRDY        0x0100u
#define INT_LATCHED     (INT_VBINT | INT_RESM | INT_DVST | INT_CTRT)    /* 0を書いて消す要因 */
#define STS_VBUS        0x0080u
#define STS_DVSQ(sts)   ((sts) >> 4 & 7u)   /* 1=リセット直後, 4以上=サスペンド */
#define STS_VALID       0x0008u             /* 新しいSETUPが届いている */
#define STS_CTSQ(sts)   ((sts) & 7u)        /* コントロール転送の段階 */
#define CTSQ_READ_STATUS    2u
#define CTSQ_WRITE_STATUS   4u

#define PID_NAK         0u              /* 「待って」と答える */
#define PID_BUF         1u              /* バッファの状態に応じて送受信する */
#define PID_STALL       2u              /* 「対応していない」と答える */
#define PID_MASK        3u
#define CTR_CCPL        0x0004u         /* DCPCTR: 要求の完了をPCに知らせる */
#define CTR_PBUSY       0x0020u
#define CTR_SQCLR       0x0100u
#define CTR_ACLRM       0x0200u
#define CTR_BSTS        0x8000u         /* CPUがバッファを使える */

#define FIFO_16BIT      0x0400u         /* FIFOSEL.MBW */
#define FIFO_ISEL       0x0020u         /* CFIFOSEL: 送信側を選ぶ */
#define FIFO_CURPIPE    0x000Fu
#define FIFO_BVAL       0x8000u         /* FIFOCTR: 書き終えた */
#define FIFO_BCLR       0x4000u         /* FIFOCTR: 捨てる */
#define FIFO_FRDY       0x2000u         /* FIFOCTR: 読み書きできる */
#define FIFO_LENGTH     0x01FFu

#define CFG_BULK        0x4000u
#define CFG_INTERRUPT   0x8000u
#define CFG_DOUBLE      0x0200u         /* 2面バッファ */
#define CFG_DIR_IN      0x0010u

#define SLI_USB0_USBI0  62u             /* USB0割り込みの要因番号 */
#define PIPE_COUNT      10u             /* 0=EP0, 1-5=バルク, 6-9=インタラプト */
#define PIPE_MASK       0x03FFu
#define SPIN_LIMIT      1000u           /* 回路の反応待ちの上限。通常は数回で終わる */

/* 0を書いた所だけが消えるレジスタ (BRDYSTSなど) で、1つのパイプの分を消す値 */
#define CLEAR_PIPE(pipe)    (uint16_t)(PIPE_MASK & ~(1u << (pipe)))

static uint8_t s_pipe_ep[PIPE_COUNT];   /* パイプに割り当てたエンドポイント。0は未使用 */
static uint8_t s_pipe_size[PIPE_COUNT]; /* 1パケットの最大の長さ */

/* EP0の、途中の転送 */
static const uint8_t *s_tx_data;
static size_t         s_tx_left;
static bool           s_tx_zlp;
static uint8_t       *s_rx_buf;
static size_t         s_rx_left;
static bool           s_rx_active;
static bool           s_rx_accepted;

static bool s_asleep;                   /* PCが休止させている */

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
    return (volatile uint16_t *)&USB0.PIPE1CTR + (pipe - 1);    /* PIPE1CTR-PIPE9CTRは連続している */
}

/* エンドポイントに割り当てたパイプ。なければ0 */
static unsigned pipe_of(uint8_t ep)
{
    for (unsigned i = 1; i < PIPE_COUNT; i++) {
        if (ep != 0 && s_pipe_ep[i] == ep) {
            return i;
        }
    }
    return 0;
}

static bool d0fifo_select(unsigned pipe)
{
    USB0.D0FIFOSEL.WORD = (uint16_t)(FIFO_16BIT | pipe);
    return wait_set(&USB0.D0FIFOSEL.WORD, FIFO_CURPIPE, (uint16_t)pipe);
}

/* 送受信を止め、設定を変えられる状態にする */
static bool pipe_stop(unsigned pipe)
{
    volatile uint16_t *ctr = pipe_ctr(pipe);

    if ((*ctr & PID_MASK) == 3u) {
        *ctr = PID_STALL;               /* 11bからは、10bを経て00bにする決まり */
    }
    *ctr = PID_NAK;
    d0fifo_select(0);
    return wait_set(ctr, CTR_PBUSY, 0);
}

/* 止めたパイプに、SQCLR (順番を戻す) とACLRM (バッファを空にする) を行う */
static void pipe_clear(unsigned pipe, uint16_t what)
{
    volatile uint16_t *ctr = pipe_ctr(pipe);

    *ctr = what;
    for (volatile unsigned i = 0; i < 32; i++) { }      /* ACLRMは100ns以上1にしておく */
    *ctr = PID_NAK;
}

bool usb_hw_ep_open(uint8_t ep, uint8_t type, uint16_t size)
{
    const bool bulk = type == USB_EP_BULK;
    const unsigned first = bulk ? 1 : 6, last = bulk ? 5 : 9;
    unsigned pipe = pipe_of(ep);

    if ((!bulk && type != USB_EP_INTERRUPT) || size == 0 || size > 64) {
        return false;                   /* アイソクロナスには対応しない */
    }
    for (unsigned i = first; pipe == 0 && i <= last; i++) {
        if (s_pipe_ep[i] == 0) {
            pipe = i;
        }
    }
    if (pipe == 0 || !pipe_stop(pipe)) {
        return false;
    }
    USB0.PIPESEL.WORD = (uint16_t)pipe;
    USB0.PIPECFG.WORD = (uint16_t)((bulk ? CFG_BULK | CFG_DOUBLE : CFG_INTERRUPT) |
                                   ((ep & USB_DIR_IN) ? CFG_DIR_IN : 0) | (ep & 0x0F));
    USB0.PIPEMAXP.WORD = size;
    USB0.PIPESEL.WORD = 0;
    pipe_clear(pipe, CTR_SQCLR | CTR_ACLRM);

    s_pipe_ep[pipe] = ep;
    s_pipe_size[pipe] = (uint8_t)size;
    USB0.BRDYSTS.WORD = CLEAR_PIPE(pipe);
    USB0.BRDYENB.WORD |= (uint16_t)(1u << pipe);
    *pipe_ctr(pipe) = PID_BUF;
    return true;
}

void usb_hw_ep_close_all(void)
{
    USB0.BRDYENB.WORD = 1;              /* EP0だけ残す */
    for (unsigned i = 1; i < PIPE_COUNT; i++) {
        if (s_pipe_ep[i] == 0) {
            continue;
        }
        pipe_stop(i);
        pipe_clear(i, CTR_SQCLR | CTR_ACLRM);
        USB0.PIPESEL.WORD = (uint16_t)i;
        USB0.PIPECFG.WORD = 0;
        USB0.PIPESEL.WORD = 0;
        s_pipe_ep[i] = 0;
    }
    USB0.BRDYSTS.WORD = 1;              /* EP0以外の、残っている知らせを消す */
}

/* 読み書きできるならD0FIFOにつなぐ。BSTSの反映が遅れて「まだ」に見えても、使えるようになればBRDYが知らせる */
static bool pipe_acquire(unsigned pipe)
{
    if (pipe == 0 || !(*pipe_ctr(pipe) & CTR_BSTS)) {
        return false;
    }
    if (d0fifo_select(pipe) && wait_set(&USB0.D0FIFOCTR.WORD, FIFO_FRDY, FIFO_FRDY)) {
        return true;
    }
    d0fifo_select(0);
    return false;
}

int usb_hw_ep_read(uint8_t ep, void *buf, size_t space)
{
    int got = -1;

    if (!pipe_acquire(pipe_of(ep))) {
        return -1;
    }
    size_t len = USB0.D0FIFOCTR.WORD & FIFO_LENGTH;
    if (len <= space) {
        if (len == 0) {
            USB0.D0FIFOCTR.WORD = FIFO_BCLR;    /* 長さ0のパケットは、読む代わりに捨てる */
        } else {
            fifo_read(&USB0.D0FIFO, buf, len);  /* 全部読むと、その面は自動で空になる */
        }
        got = (int)len;
    }
    d0fifo_select(0);
    return got;
}

bool usb_hw_ep_write(uint8_t ep, const void *data, size_t len)
{
    unsigned pipe = pipe_of(ep);

    /* 停止中に入れると、解除のときに捨てられてしまう */
    if (usb_hw_ep_is_stalled(ep) || !pipe_acquire(pipe)) {
        return false;
    }
    fifo_write(&USB0.D0FIFO, data, len);
    if (len < s_pipe_size[pipe]) {
        USB0.D0FIFOCTR.WORD = FIFO_BVAL;        /* 満杯でないときは「ここまで」と知らせる */
    }
    d0fifo_select(0);
    return true;
}

void usb_hw_ep_flush(uint8_t ep)
{
    unsigned pipe = pipe_of(ep);

    if (pipe == 0) {
        return;
    }
    uint16_t pid = *pipe_ctr(pipe) & PID_MASK;
    if (pipe_stop(pipe)) {
        pipe_clear(pipe, CTR_ACLRM);
    }
    *pipe_ctr(pipe) = pid;
}

void usb_hw_ep_stall(uint8_t ep)
{
    unsigned pipe = pipe_of(ep);

    if (pipe != 0) {
        pipe_stop(pipe);
        *pipe_ctr(pipe) = PID_STALL;
    }
}

void usb_hw_ep_clear_stall(uint8_t ep)
{
    unsigned pipe = pipe_of(ep);

    if (pipe != 0) {
        pipe_stop(pipe);
        pipe_clear(pipe, CTR_SQCLR | CTR_ACLRM);
        *pipe_ctr(pipe) = PID_BUF;
    }
}

bool usb_hw_ep_is_open(uint8_t ep)
{
    return pipe_of(ep) != 0;
}

bool usb_hw_ep_is_stalled(uint8_t ep)
{
    unsigned pipe = pipe_of(ep);

    return pipe != 0 && (*pipe_ctr(pipe) & PID_STALL) != 0;
}

/* ---- EP0 (コントロール転送) ---- */

static bool cfifo_select(uint16_t isel)
{
    USB0.CFIFOSEL.WORD = FIFO_16BIT | isel;
    return wait_set(&USB0.CFIFOSEL.WORD, FIFO_ISEL | FIFO_CURPIPE, isel);
}

/* 返事の続きを1パケット分、FIFOに入れる */
static void ep0_send_next(void)
{
    size_t len = s_tx_left < USB_EP0_SIZE ? s_tx_left : USB_EP0_SIZE;

    if (len == 0 && !s_tx_zlp) {
        return;                                 /* すべて送った。PCの「受け取った」を待つ */
    }
    if (!cfifo_select(FIFO_ISEL) || !wait_set(&USB0.CFIFOCTR.WORD, FIFO_FRDY, FIFO_FRDY)) {
        USB0.DCPCTR.WORD = PID_STALL;
        return;
    }
    fifo_write(&USB0.CFIFO, s_tx_data, len);
    if (len < USB_EP0_SIZE) {
        USB0.CFIFOCTR.WORD = FIFO_BVAL;
        s_tx_zlp = false;
    }
    s_tx_data += len;
    s_tx_left -= len;
}

void usb_hw_ep0_send(const void *data, size_t len, bool zlp)
{
    s_tx_data = data;
    s_tx_left = len;
    s_tx_zlp = zlp || len == 0;
    ep0_send_next();
    if ((USB0.DCPCTR.WORD & PID_MASK) == PID_NAK) {
        USB0.DCPCTR.WORD = PID_BUF;
    }
}

void usb_hw_ep0_receive(void *buf, size_t len)
{
    s_rx_buf = buf;
    s_rx_left = len;
    s_rx_accepted = false;
    s_rx_active = cfifo_select(0);
    USB0.DCPCTR.WORD = s_rx_active ? PID_BUF : PID_STALL;
}

void usb_hw_ep0_ack(void)
{
    USB0.DCPCTR.WORD = CTR_CCPL | PID_BUF;
}

void usb_hw_ep0_stall(void)
{
    USB0.DCPCTR.WORD = PID_STALL;               /* 次のSETUPが届くと、回路が自動で解く */
}

static void ep0_received(void)
{
    if (!s_rx_active || !wait_set(&USB0.CFIFOCTR.WORD, FIFO_FRDY, FIFO_FRDY)) {
        return;
    }
    size_t len = USB0.CFIFOCTR.WORD & FIFO_LENGTH;
    if (len == 0 || len > s_rx_left) {          /* 約束より短い、または長い */
        USB0.CFIFOCTR.WORD = FIFO_BCLR;
        s_rx_active = false;
        return;                                 /* s_rx_acceptedがfalseなので、最後にSTALLで答える */
    }
    fifo_read(&USB0.CFIFO, s_rx_buf, len);
    s_rx_buf += len;
    s_rx_left -= len;
    if (s_rx_left == 0) {
        s_rx_active = false;
        s_rx_accepted = usb_device_on_ep0_received();
    }
}

static void ep0_setup(void)
{
    usb_setup_t setup;
    uint16_t req = USB0.USBREQ.WORD;

    setup.bmRequestType = (uint8_t)req;
    setup.bRequest = (uint8_t)(req >> 8);
    setup.wValue = USB0.USBVAL;
    setup.wIndex = USB0.USBINDX;
    setup.wLength = USB0.USBLENG;

    /* 前の要求の残りを片付ける。VALIDを消すまで、回路はDCPCTRへの書き込みを受け付けない */
    s_tx_left = 0;
    s_tx_zlp = false;
    s_rx_active = false;
    USB0.CFIFOCTR.WORD = FIFO_BCLR;
    USB0.BRDYSTS.WORD = CLEAR_PIPE(0);
    USB0.BEMPSTS.WORD = CLEAR_PIPE(0);
    USB0.INTSTS0.WORD = (uint16_t)~STS_VALID;

    if (setup.bmRequestType == 0 && setup.bRequest == USB_REQ_SET_ADDRESS) {
        return;                                 /* 回路が自動で答える */
    }
    usb_device_on_setup(&setup);
}

/* 送受信が終わった後の、締めくくりの段階 */
static void ep0_status(uint16_t stage)
{
    if (stage == CTSQ_READ_STATUS) {
        usb_hw_ep0_ack();
    } else if (stage == CTSQ_WRITE_STATUS) {
        if (s_rx_accepted) {
            usb_hw_ep0_ack();
        } else {
            usb_hw_ep0_stall();
        }
    }
}

/* ---- 接続と割り込み ---- */

static bool s_hidden;                   /* わざと切り離している */

static void vbus_changed(void)
{
    bool present = (USB0.INTSTS0.WORD & STS_VBUS) != 0 && !s_hidden;

    USB0.SYSCFG.BIT.DPRPU = present;            /* D+を引き上げると、PCが接続に気づく */
    usb_device_on_vbus(present);
}

void usb_hw_attach(bool attach)
{
    s_hidden = !attach;
    vbus_changed();
}

static void sleep_changed(bool asleep)
{
    s_asleep = asleep;
    usb_device_on_suspend(asleep);
}

static void bus_state_changed(uint16_t dvsq)
{
    if (dvsq == 1) {
        s_rx_active = false;
        s_tx_left = 0;
        s_tx_zlp = false;
        usb_hw_ep_close_all();
        usb_device_on_reset();
    } else if (dvsq >= 4) {
        sleep_changed(true);
    }
}

/* 信号 (K状態) を約10ms出すところまで回路が行い、WKUPは自動で0に戻る。休止中にだけ呼ぶ */
void usb_hw_wakeup(void)
{
    USB0.DVSTCTR0.BIT.WKUP = 1;
}

void __attribute__((interrupt)) usb0_usbi0_isr(void)
{
    uint16_t sts;

    /* 処理の間に次の出来事が起きることがあるので、なくなるまで繰り返す */
    while (((sts = USB0.INTSTS0.WORD) & (INT_LATCHED | INT_BRDY | INT_BEMP)) != 0) {
        /* 1を書いた所は変わらない。見つけた要因だけを消す */
        USB0.INTSTS0.WORD = (uint16_t)~(sts & INT_LATCHED);

        if (sts & INT_VBINT) {
            vbus_changed();
        }
        /* PCが起きたときはRESMが来る。こちらから起こしたときは来ないので、状態の番号で気づく */
        if ((sts & INT_RESM) || (s_asleep && STS_DVSQ(sts) < 4)) {
            sleep_changed(false);
        }
        if (sts & INT_DVST) {
            bus_state_changed(STS_DVSQ(sts));
        }

        uint16_t brdy = USB0.BRDYSTS.WORD & USB0.BRDYENB.WORD;
        USB0.BRDYSTS.WORD = (uint16_t)(PIPE_MASK & ~brdy);
        uint16_t bemp = USB0.BEMPSTS.WORD & USB0.BEMPENB.WORD;
        USB0.BEMPSTS.WORD = (uint16_t)(PIPE_MASK & ~bemp);

        /* EP0は「データ → 締めくくり」の順。新しいSETUPがあれば、前の要求の残りは扱わない */
        if (!(sts & STS_VALID)) {
            if (brdy & 1u) {
                ep0_received();
            }
            if (bemp & 1u) {
                ep0_send_next();
            }
        }
        if (sts & INT_CTRT) {
            if (sts & STS_VALID) {
                ep0_setup();
            } else {
                ep0_status(STS_CTSQ(sts));
            }
        }
        for (unsigned i = 1; i < PIPE_COUNT; i++) {
            if ((brdy >> i & 1u) && s_pipe_ep[i] != 0) {
                usb_device_on_endpoint(s_pipe_ep[i]);
            }
        }
    }
}

bool usb_hw_init(void)
{
    SYSTEM.PRCR.WORD = 0xA503;          /* クロック・モジュールストップの保護解除 */
    SYSTEM.SCKCR2.WORD = 0x0041;        /* USBクロック = PLL 240MHz / 5 = 48MHz */
    (void)SYSTEM.SCKCR2.WORD;
    MSTP(USB0) = 0;                     /* USB0に動作クロックを供給 */
    (void)MSTP(USB0);
    SYSTEM.PRCR.WORD = 0xA500;

    MPC.PWPR.BIT.B0WI = 0;
    MPC.PWPR.BIT.PFSWE = 1;
    MPC.P16PFS.BYTE = 0x11;             /* P16 = USB0_VBUS (接続の検出) */
    MPC.PWPR.BIT.PFSWE = 0;
    MPC.PWPR.BIT.B0WI = 1;
    PORT1.PMR.BIT.B6 = 1;

    USB0.SYSCFG.BIT.SCKE = 1;
    if (!wait_set(&USB0.SYSCFG.WORD, 0x0400, 0x0400)) {
        return false;
    }
    USB0.SYSCFG.BIT.DRPD = 0;           /* デバイスとして使う */
    USB0.SYSCFG.BIT.DCFM = 0;
    USB0.SYSCFG.BIT.USBE = 1;
    USB0.PHYSLEW.LONG = 0x5;            /* デバイスのときの、信号の立ち上がりの設定 */
    USB.DPUSR0R.BIT.FIXPHY0 = 0;

    USB0.DCPMAXP.WORD = USB_EP0_SIZE;
    USB0.BRDYENB.WORD = 1;              /* EP0の受信と、送信の完了 */
    USB0.BEMPENB.WORD = 1;
    USB0.INTSTS0.WORD = 0;
    USB0.INTENB0.WORD = INT_LATCHED | INT_BRDY | INT_BEMP;

    ICU.SLIBR185.BYTE = SLI_USB0_USBI0; /* USB0割り込みをベクタ185に割り当て */
    IPR(PERIB, INTB185) = USB_OS_INTERRUPT_PRIORITY;
    IR(PERIB, INTB185) = 0;
    IEN(PERIB, INTB185) = 1;

    uint32_t key = usb_os_lock();
    vbus_changed();                     /* すでにつながっていれば、変化の割り込みは来ない */
    usb_os_unlock(key);
    return true;
}
