/* lib/usb_msc.cを、PCの上で試す。回路とPCの役は、lib/test/fake_hw.hの偽物が行う */
#include "fake_hw.h"
#include "usb_descriptors.h"
#include "usb_msc.h"

enum { BLOCKS = 32, OUT = 0x01, IN = 0x81 };
static uint8_t s_data[BLOCKS][512];
static bool    s_broken;                /* 読み書きを失敗させる */

static bool fake_read(uint32_t block, uint32_t offset, void *buf, uint32_t size)
{
    CHECK(size <= 64 && block * 512 + offset + size <= sizeof(s_data));
    memcpy(buf, &s_data[block][offset], size);
    return !s_broken;
}

static bool fake_write(uint32_t block, uint32_t offset, const void *buf, uint32_t size)
{
    CHECK(size <= 64 && block * 512 + offset + size <= sizeof(s_data));
    if (!s_broken) {
        memcpy(&s_data[block][offset], buf, size);
    }
    return !s_broken;
}

static const usb_msc_disk_t s_disk = { "RX65N", "RAM Disk", "1.0", BLOCKS, fake_read, fake_write };

/* ---- USBメモリのドライバの役 ---- */

enum { PASSED, FAILED, PHASE, NO_ANSWER = -1 };
static uint32_t s_tag, s_residue;
static size_t   s_got;                  /* 受け取ったデータの長さ */
static bool     s_data_stalled;

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int send_command(const uint8_t *command, uint32_t length, bool to_pc)
{
    uint8_t cbw[31] = { 'U', 'S', 'B', 'C' };

    put32(cbw + 4, ++s_tag);
    put32(cbw + 8, length);
    cbw[12] = to_pc ? 0x80 : 0;
    cbw[14] = 10;
    memcpy(cbw + 15, command, 10);
    return host_send(OUT, cbw, sizeof(cbw));
}

static int receive_status(void)
{
    uint8_t csw[64];
    int n = host_receive(IN, csw);

    if (n == HOST_STALL) {
        CHECK(request(0x02, 1, 0, IN, 0) == ACKED);
        n = host_receive(IN, csw);
    }
    if (n != 13 || memcmp(csw, "USBS", 4) != 0) {
        return NO_ANSWER;
    }
    CHECK(get32(csw + 4) == s_tag);
    s_residue = get32(csw + 8);
    return csw[12];
}

static int command_in(const uint8_t *command, void *buf, uint32_t length)
{
    uint8_t packet[64];

    s_got = 0;
    CHECK(send_command(command, length, true) == 31);
    while (s_got < length) {
        int n = host_receive(IN, packet);
        s_data_stalled = n == HOST_STALL;
        if (s_data_stalled) {
            CHECK(request(0x02, 1, 0, IN, 0) == ACKED);
            break;
        }
        CHECK(n >= 0 && s_got + (size_t)n <= length);
        if (n < 0) {
            return NO_ANSWER;
        }
        memcpy((uint8_t *)buf + s_got, packet, (size_t)n);
        s_got += (size_t)n;
        if (n < 64) {
            break;
        }
    }
    return receive_status();
}

static int command_out(const uint8_t *command, const void *buf, uint32_t length)
{
    CHECK(send_command(command, length, false) == 31);
    for (uint32_t sent = 0; sent < length; sent += 64) {
        size_t n = length - sent < 64 ? length - sent : 64;
        CHECK(host_send(OUT, (const uint8_t *)buf + sent, n) == (int)n);
    }
    return receive_status();
}

static int simple(uint8_t code, uint8_t arg4)
{
    const uint8_t command[10] = { code, 0, 0, 0, arg4 };

    return command_out(command, NULL, 0);
}

static int sense(void)
{
    const uint8_t command[10] = { 0x03, 0, 0, 0, 18 };
    uint8_t buf[18] = { 0 };

    CHECK(command_in(command, buf, sizeof(buf)) == PASSED && s_got == 18 && buf[0] == 0x70);
    return buf[2] << 8 | buf[12];
}

static int transfer(uint8_t code, uint32_t block, uint32_t count, void *buf, uint32_t length)
{
    const uint8_t command[10] = { code, 0, (uint8_t)(block >> 24), (uint8_t)(block >> 16), (uint8_t)(block >> 8),
                                  (uint8_t)block, 0, (uint8_t)(count >> 8), (uint8_t)count };

    return code == 0x28 ? command_in(command, buf, length) : command_out(command, buf, length);
}

/* ---- 試験 ---- */

static void test_enumeration(void)
{
    usb_device_on_reset();
    CHECK(request(0x80, 6, 0x0200, 0, 255) == SENT && s_reply_len == 32 && s_reply[2] == 32);
    size_t pos = 0;
    while (pos < s_reply_len && s_reply[pos] != 0) {
        pos += s_reply[pos];
    }
    CHECK(pos == s_reply_len);
    CHECK(request(0x80, 6, 0x0303, 0x0409, 255) == SENT && s_reply_len >= 2 + 2 * 12);  /* 通し番号は12文字以上 */
    CHECK(request(0xA1, 0xFE, 0, 0, 1) == STALLED);
    CHECK(request(0x00, 9, 1, 0, 0) == ACKED);
    CHECK(request(0xA1, 0xFE, 0, 0, 1) == SENT && s_reply_len == 1 && s_reply[0] == 0);
    CHECK(request(0x21, 0x55, 0, 0, 0) == STALLED);
}

static void test_information(void)
{
    static const uint8_t inquiry[10] = { 0x12 }, detail[10] = { 0x12, 1, 0x80 }, capacity[10] = { 0x25 };
    static const uint8_t formats[10] = { 0x23 }, mode[10] = { 0x1A, 0, 0x3F };
    uint8_t buf[256];

    CHECK(command_in(inquiry, buf, 36) == PASSED && s_got == 36 && s_residue == 0);
    CHECK(buf[1] == 0x80 && buf[4] == 31 && memcmp(buf + 8, "RX65N   RAM Disk        1.0 ", 28) == 0);
    CHECK(command_in(inquiry, buf, 5) == PASSED && s_got == 5);
    CHECK(command_in(inquiry, buf, 255) == PASSED && s_got == 36 && s_residue == 219);
    CHECK(command_in(detail, buf, 255) == FAILED && s_data_stalled && s_residue == 255);
    CHECK(sense() == 0x0524 && sense() == 0);           /* 理由は、1回聞くと消える */

    CHECK(command_in(capacity, buf, 8) == PASSED && memcmp(buf, "\0\0\0\x1F\0\0\2\0", 8) == 0);
    CHECK(command_in(formats, buf, 252) == PASSED && s_got == 12 && buf[3] == 8 && buf[8] == 2);
    CHECK(command_in(mode, buf, 192) == PASSED && s_got == 4 && buf[2] == 0);
    CHECK(simple(0x00, 0) == PASSED && simple(0x1E, 1) == PASSED && simple(0x35, 0) == PASSED);
    CHECK(simple(0xA3, 0) == FAILED && sense() == 0x0520);
}

static void test_read_write(void)
{
    static uint8_t data[BLOCKS * 512], got[BLOCKS * 512];

    srand(1);
    for (size_t i = 0; i < sizeof(data); i++) {
        data[i] = (uint8_t)rand();
    }
    CHECK(transfer(0x2A, 0, BLOCKS, data, sizeof(data)) == PASSED && s_residue == 0);
    CHECK(memcmp(s_data, data, sizeof(data)) == 0);
    for (uint32_t count = 1; count <= BLOCKS; count++) {
        uint32_t block = (uint32_t)rand() % (BLOCKS - count + 1);
        CHECK(transfer(0x28, block, count, got, count * 512) == PASSED && s_got == count * 512 && s_residue == 0);
        CHECK(memcmp(got, data + block * 512, count * 512) == 0);
    }
    for (int i = 0; i < 2000; i++) {                    /* でたらめな順の読み書き */
        uint32_t count = (uint32_t)rand() % 4 + 1, block = (uint32_t)rand() % (BLOCKS - count + 1);
        if (rand() % 2) {
            for (uint32_t k = 0; k < count * 512; k++) {
                data[block * 512 + k] = (uint8_t)rand();
            }
            CHECK(transfer(0x2A, block, count, data + block * 512, count * 512) == PASSED);
        } else {
            CHECK(transfer(0x28, block, count, got, count * 512) == PASSED);
            CHECK(memcmp(got, data + block * 512, count * 512) == 0);
        }
    }
    CHECK(transfer(0x28, 0, 0, got, 0) == PASSED);
}

/* 断る場合。どの後でも、次の命令は正しく動く */
static void test_errors(void)
{
    static const uint8_t reversed[10] = { 0x28, [8] = 1 };      /* 読む命令に、書く向きのデータを付ける */
    static uint8_t buf[2048], before[sizeof(s_data)];

    memcpy(before, s_data, sizeof(s_data));
    CHECK(transfer(0x28, BLOCKS, 1, buf, 512) == FAILED && s_data_stalled && sense() == 0x0521);
    CHECK(transfer(0x28, BLOCKS - 1, 2, buf, 1024) == FAILED && sense() == 0x0521);
    CHECK(transfer(0x28, 0xFFFFFFFF, 2, buf, 1024) == FAILED && sense() == 0x0521);
    memset(buf, 0x55, sizeof(buf));
    CHECK(transfer(0x2A, BLOCKS - 1, 2, buf, 1024) == FAILED && s_residue == 1024 && sense() == 0x0521);

    /* 命令の中の長さと、PCが用意した長さが食い違う */
    CHECK(transfer(0x28, 0, 2, buf, 512) == PHASE && simple(0, 0) == PASSED);
    memset(buf, 0x55, sizeof(buf));
    CHECK(transfer(0x2A, 0, 1, buf, 1024) == PHASE && simple(0, 0) == PASSED);
    CHECK(transfer(0x2A, 0, 2, buf, 512) == PHASE && simple(0, 0) == PASSED);
    CHECK(transfer(0x28, 0, 1, buf, 0) == PHASE && simple(0, 0) == PASSED);
    CHECK(command_out(reversed, buf, 512) == PHASE && simple(0, 0) == PASSED);
    CHECK(memcmp(before, s_data, sizeof(s_data)) == 0);
    CHECK(transfer(0x28, 0, 1, buf, 1024) == PASSED && s_got == 512 && s_residue == 512);

    s_broken = true;
    CHECK(transfer(0x28, 0, 1, buf, 512) == FAILED && sense() == 0x0311);
    CHECK(transfer(0x2A, 0, 1, buf, 512) == FAILED && sense() == 0x0311);
    s_broken = false;
    CHECK(transfer(0x28, 0, 1, buf, 512) == PASSED && memcmp(buf, before, 512) == 0);
}

static void recover(void)
{
    CHECK(request(0x21, 0xFF, 0, 0, 0) == ACKED);
    CHECK(request(0x02, 1, 0, IN, 0) == ACKED && request(0x02, 1, 0, OUT, 0) == ACKED);
    CHECK(simple(0x00, 0) == PASSED);
}

/* 形の壊れた命令の後は、リセットするまで何も受け付けない */
static void test_recovery(void)
{
    static const uint8_t read4[10] = { 0x28, [8] = 4 }, write1[10] = { 0x2A, [5] = 1, [8] = 1 };
    static const size_t lengths[] = { 0, 30, 32, 64 };
    uint8_t junk[64] = { 'U', 'S', 'B', 'C' }, buf[64];

    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        CHECK(host_send(OUT, junk, lengths[i]) >= 0);
        CHECK(host_receive(IN, buf) == HOST_STALL && host_send(OUT, junk, 31) == HOST_STALL);
        CHECK(request(0x02, 1, 0, IN, 0) == ACKED && host_receive(IN, buf) == HOST_STALL);
        recover();
    }
    junk[0] = 'X';
    CHECK(host_send(OUT, junk, 31) == 31 && host_receive(IN, buf) == HOST_STALL);
    recover();

    /* 読み書きの途中でのリセット */
    CHECK(send_command(read4, 2048, true) == 31 && host_receive(IN, buf) == 64);
    recover();
    CHECK(send_command(write1, 512, false) == 31 && host_send(OUT, s_data[1], 64) == 64);
    recover();

    /* 読み出しの途中で切断 */
    CHECK(send_command(read4, 2048, true) == 31);
    usb_device_attach(false);
    usb_device_attach(true);
    usb_device_on_reset();
    CHECK(request(0x00, 9, 1, 0, 0) == ACKED && simple(0x00, 0) == PASSED);
}

static void test_eject(void)
{
    static const uint8_t inquiry[10] = { 0x12 }, capacity[10] = { 0x25 };
    uint8_t buf[512] = { 0 };

    usb_msc_load();                                     /* 取り出していなければ、何も起きない */
    CHECK(!usb_msc_is_ejected() && simple(0x00, 0) == PASSED);
    CHECK(simple(0x1B, 0) == PASSED && !usb_msc_is_ejected());      /* 回転を止めるだけ */
    for (int i = 0; i < 2; i++) {
        CHECK(simple(0x1B, 2) == PASSED && usb_msc_is_ejected());
        CHECK(simple(0x00, 0) == FAILED && sense() == 0x023A);
        CHECK(transfer(0x28, 0, 1, buf, 512) == FAILED && sense() == 0x023A);
        CHECK(transfer(0x2A, 0, 1, buf, 512) == FAILED && sense() == 0x023A);
        CHECK(command_in(capacity, buf, 8) == FAILED && sense() == 0x023A);
        CHECK(command_in(inquiry, buf, 36) == PASSED);
        if (i == 0) {
            usb_msc_load();
        } else {
            CHECK(simple(0x1B, 3) == PASSED);           /* PCから入れ直す */
        }
        CHECK(!usb_msc_is_ejected());
        CHECK(simple(0x00, 0) == FAILED && sense() == 0x0628);      /* 1回だけ「入れ替わった」と伝える */
        CHECK(simple(0x00, 0) == PASSED);
    }
    CHECK(simple(0x1B, 2) == PASSED);
    usb_device_on_reset();                              /* 接続をやり直すと、入った状態に戻る */
    CHECK(request(0x00, 9, 1, 0, 0) == ACKED && !usb_msc_is_ejected() && simple(0x00, 0) == PASSED);
}

int main(void)
{
    usb_msc_init(&s_disk);
    CHECK(usb_device_init(&usb_descriptors, &usb_msc_class));
    test_enumeration();
    test_information();
    test_read_write();
    test_errors();
    test_recovery();
    test_eject();
    return test_result();
}
