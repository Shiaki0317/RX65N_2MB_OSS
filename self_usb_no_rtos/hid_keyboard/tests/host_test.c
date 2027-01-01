/* lib/usb_hid.cを、PCの上で試す。回路とPCの役は、lib/test/fake_hw.hの偽物が行う */
#include "fake_hw.h"
#include "usb_descriptors.h"
#include "usb_hid.h"

static void test_enumeration(void)
{
    CHECK(!usb_hid_ready());
    usb_device_on_reset();
    CHECK(request(0x80, 6, 0x0200, 0, 255) == SENT && s_reply_len == 34 && s_reply[2] == 34 && s_reply[4] == 1);
    size_t pos = 0;
    while (pos < s_reply_len && s_reply[pos] != 0) {
        if (s_reply[pos + 1] == USB_DESC_HID) {         /* 構成記述子に書いた長さが、実物と合っている */
            CHECK(s_reply[pos + 7] == sizeof(usb_hid_keyboard_report) && s_reply[pos + 8] == 0);
        }
        pos += s_reply[pos];
    }
    CHECK(pos == s_reply_len);
    CHECK(request(0x81, 6, 0x2200, 0, 63) == STALLED);  /* 構成を選ぶ前 */
    CHECK(request(0x00, 9, 1, 0, 0) == ACKED && s_ep[0x81].open && usb_hid_ready());
    CHECK(request(0x81, 6, 0x2200, 0, 255) == SENT && s_reply_len == 63);
    CHECK(s_reply[0] == 0x05 && s_reply[62] == 0xC0);
    CHECK(request(0x81, 6, 0x2300, 0, 255) == STALLED);
    CHECK(request(0x81, 6, 0x2200, 1, 255) == STALLED); /* ないインターフェース */
}

/* レポート記述子の示す長さが、usb_hid_keyboard_tと同じ8バイトになる */
static void test_report_descriptor(void)
{
    const uint8_t *d = usb_hid_keyboard_report;
    unsigned size = 0, count = 0, input = 0, output = 0;

    for (size_t i = 0; i < sizeof(usb_hid_keyboard_report) && d[i] != 0xC0; i += 1u + (d[i] & 3u)) {
        switch (d[i] & 0xFCu) {
        case 0x74: size = d[i + 1]; break;
        case 0x94: count = d[i + 1]; break;
        case 0x80: input += size * count; break;
        case 0x90: output += size * count; break;
        default: break;
        }
    }
    CHECK(input == 8 * sizeof(usb_hid_keyboard_t) && output == 8);
}

static void test_requests(void)
{
    CHECK(request(0x21, 0x0A, 0x0500, 0, 0) == ACKED);
    CHECK(request(0xA1, 0x02, 0, 0, 1) == SENT && s_reply[0] == 5);
    CHECK(request(0xA1, 0x03, 0, 0, 1) == SENT && s_reply[0] == 1);
    CHECK(request(0x21, 0x0B, 0, 0, 0) == ACKED);
    CHECK(request(0xA1, 0x03, 0, 0, 1) == SENT && s_reply[0] == 0);
    CHECK(request(0x21, 0x09, 0x0200, 0, 1) == RECEIVING);
    *s_receive = 0x02;
    CHECK(usb_hid_leds() == 0);                         /* 届き終わるまで変わらない */
    CHECK(usb_device_on_ep0_received() && usb_hid_leds() == 0x02);
    CHECK(request(0x21, 0x09, 0x0200, 0, 2) == STALLED);
    CHECK(request(0x21, 0x55, 0, 0, 0) == STALLED);
}

static void test_send(void)
{
    usb_hid_keyboard_t key = { .keys = { USB_KEY_A } }, up = { 0 };
    uint8_t got[64];

    CHECK(usb_hid_send(&key, sizeof(key)) && !usb_hid_ready());
    CHECK(!usb_hid_send(&up, sizeof(up)));              /* 受け取られるまで、次は預からない */
    CHECK(host_receive(0x81, got) == 8 && memcmp(got, &key, 8) == 0 && usb_hid_ready());
    CHECK(host_receive(0x81, got) == HOST_NAK);         /* 変化がなければ、何も送らない */
    CHECK(request(0xA1, 0x01, 0x0100, 0, 8) == SENT && s_reply_len == 8 && memcmp(s_reply, &key, 8) == 0);
    CHECK(usb_hid_send(&up, sizeof(up)) && host_receive(0x81, got) == 8 && memcmp(got, &up, 8) == 0);
    CHECK(!usb_hid_send(got, 9));

    /* 停止中は預からない。解除すると送れる */
    CHECK(request(0x02, 3, 0, 0x81, 0) == ACKED && !usb_hid_send(&key, sizeof(key)));
    CHECK(request(0x02, 1, 0, 0x81, 0) == ACKED && usb_hid_send(&key, sizeof(key)));

    /* 受け取られないまま切断しても、次の接続では送れる */
    usb_device_attach(false);
    CHECK(!usb_hid_ready() && !usb_hid_send(&up, sizeof(up)));
    usb_device_attach(true);
    usb_device_on_reset();
    CHECK(!usb_hid_ready() && request(0x00, 9, 1, 0, 0) == ACKED && usb_hid_ready() && usb_hid_leds() == 0);
    CHECK(host_receive(0x81, got) == HOST_NAK);         /* 前の接続の残りを送らない */
}

int main(void)
{
    CHECK(usb_device_init(&usb_descriptors, &usb_hid_class));
    test_enumeration();
    test_report_descriptor();
    test_requests();
    test_send();
    return test_result();
}
