/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "fat.h"
#include "log.h"
#include "tusb.h"
#include "usb_port.h"

/* ---- 表示する文の組み立て ---- */

#define LINE_BYTES 160          /* 1つの文の長さ。超えた分は切り捨てる */

typedef struct {
    char text[LINE_BYTES];
    unsigned len;
} line_t;

static void add_text(line_t *line, const char *s)
{
    while (*s != '\0' && line->len < LINE_BYTES - 3) {      /* 改行と終わりの印の分を残す */
        line->text[line->len++] = *s++;
    }
    line->text[line->len] = '\0';
}

static void add_number(line_t *line, uint32_t value, unsigned base, unsigned digits)
{
    char s[11];
    unsigned i = sizeof(s) - 1;

    s[i] = '\0';
    do {
        s[--i] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value != 0 || sizeof(s) - 1 - i < digits);
    add_text(line, &s[i]);
}

static void add_newline(line_t *line)
{
    /* 日本語の文字の途中で切り捨てていたら、その文字を消す */
    if (line->len == LINE_BYTES - 3) {
        while (line->len > 0 && (line->text[line->len - 1] & 0xC0) == 0x80) {
            line->len--;
        }
        if (line->len > 0 && (line->text[line->len - 1] & 0x80)) {
            line->len--;
        }
    }
    strcpy(&line->text[line->len], "\r\n");
}

/* ---- LEDの点滅 ---- */

static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}

/* ---- USB0_1の5V ---- */

/* 5Vを出し、過電流なら止める。スイッチが押されたら入れ直す */
static void power_poll(void)
{
    static uint32_t last, same_ms, over_ms;
    static uint8_t stable, previous;
    static uint32_t wait_ms = SWITCH_POLL_MS;   /* 5Vを出すまでの残り時間。0なら待っていない */
    static bool on;
    uint8_t now;

    if (!board_every(&last, SWITCH_POLL_MS)) {
        return;
    }
    now = board_sw_read() & POWER_SW;
    same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
    previous = now;
    if (now != stable && same_ms >= SWITCH_DEBOUNCE_MS) {
        stable = now;
        if (stable && wait_ms == 0) {
            usb_port_vbus(false);
            on = false;
            wait_ms = POWER_OFF_MS;
            app_log("POWER: off\r\n");
        }
    }

    if (wait_ms > 0) {
        wait_ms -= SWITCH_POLL_MS;
        if (wait_ms == 0) {
            usb_port_vbus(true);
            on = true;
            over_ms = 0;
            board_led_off(ERROR_LED);
            app_log("POWER: on\r\n");
        }
    } else if (on) {
        over_ms = usb_port_overcurrent() ? over_ms + SWITCH_POLL_MS : 0;
        if (over_ms >= OVERCURRENT_MS) {
            usb_port_vbus(false);
            on = false;
            board_led_on(ERROR_LED);
            app_log("POWER: overcurrent, stopped. Unplug the device and press SW1\r\n");
        }
    }

    if (usb_port_poll() && on) {
        usb_port_vbus(false);       /* 機器の状態も分からないので、5Vを入れ直して最初から始める */
        on = false;
        wait_ms = POWER_OFF_MS;
        app_log("USB: bus stopped, restarting\r\n");
    }
}

/* ---- USB ---- */

static bool s_usb_running;      /* falseなら、ジャンパの誤りで何もしない */

static void usb_start(void)
{
    const tusb_rhport_init_t init = {
        .role  = TUSB_ROLE_HOST,
        .speed = TUSB_SPEED_FULL,
    };

    if (!usb_port_init()) {
        board_led_on(ERROR_LED);
        app_log("POWER: J16 is not in the host position. Turn off the board and check J7, J16 and USB0_2\r\n");
        return;
    }
    if (!tusb_init(0, &init)) {
        app_fault("tusb_init", 0);
    }
    s_usb_running = true;       /* 5Vは、機器を受け入れる準備ができてから、power_pollが出す */
}

static bool s_known_device;     /* キーボードかUSBメモリとして使えた。認識は1台ずつ進むので、1つで足りる */
static uint8_t s_ready_devices; /* 使える機器。ビットの番号がアドレス */

static void add_device_id(line_t *line, uint16_t vid, uint16_t pid)
{
    add_number(line, vid, 16, 4);
    add_text(line, ":");
    add_number(line, pid, 16, 4);
}

/* 機器が最初の自己紹介をした */
void tuh_enum_descriptor_device_cb(uint8_t daddr, const tusb_desc_device_t *desc)
{
    line_t line = { .len = 0 };

    (void)daddr;
    s_known_device = false;
    add_text(&line, "USB: found ");
    add_device_id(&line, desc->idVendor, desc->idProduct);
    if (desc->bDeviceClass == TUSB_CLASS_HUB) {
        add_text(&line, " (hub)");
    }
    add_newline(&line);
    app_log(line.text);
}

/* 設定が終わった。キーボードとUSBメモリの_cb関数は、この前に呼ばれる */
void tuh_mount_cb(uint8_t daddr)
{
    (void)daddr;
    if (!s_known_device) {
        app_log("USB: not a keyboard or a USB memory\r\n");
    }
}

/* 抜かれた */
void tuh_umount_cb(uint8_t daddr)
{
    line_t line = { .len = 0 };
    uint16_t vid, pid;

    s_ready_devices &= (uint8_t)~(1u << daddr);
    if (s_ready_devices == 0) {
        board_led_off(USB_LED);
    }
    (void)tuh_vid_pid_get(daddr, &vid, &pid);
    add_text(&line, "USB: removed ");
    add_device_id(&line, vid, pid);
    add_newline(&line);
    app_log(line.text);
}

static void device_ready(uint8_t daddr, const char *text)
{
    s_known_device = true;
    s_ready_devices |= (uint8_t)(1u << daddr);
    board_led_on(USB_LED);
    app_log(text);
}

/* ---- キーボード ---- */

static uint8_t s_previous_keys[CFG_TUH_DEVICE_MAX][6];     /* 機器ごとに覚える */

void tuh_hid_mount_cb(uint8_t daddr, uint8_t idx, const uint8_t *report_desc, uint16_t desc_len)
{
    (void)report_desc;
    (void)desc_len;
    if (tuh_hid_interface_protocol(daddr, idx) != HID_ITF_PROTOCOL_KEYBOARD) {
        return;                 /* マウスや、音量キーなどの付属の機能は使わない */
    }
    memset(s_previous_keys[daddr - 1], 0, sizeof(s_previous_keys[0]));
    device_ready(daddr, "KEYBOARD: ready\r\n");
    (void)tuh_hid_receive_report(daddr, idx);
}

/* 新しく押されたキーを、文字にして送る。配列は英語キーボード */
static void show_keys(const hid_keyboard_report_t *report, uint8_t previous[6])
{
    static const uint8_t table[128][2] = { HID_KEYCODE_TO_ASCII };
    bool shift = (report->modifier & (KEYBOARD_MODIFIER_LEFTSHIFT | KEYBOARD_MODIFIER_RIGHTSHIFT)) != 0;

    if (report->keycode[0] == 0x01) {
        return;                 /* 同時に押しすぎて、キーボードが判別できない */
    }
    for (unsigned i = 0; i < sizeof(report->keycode); i++) {
        uint8_t key = report->keycode[i];
        char text[] = { 0, 0 };

        if (key == 0 || key >= TU_ARRAY_SIZE(table) || memchr(previous, key, sizeof(report->keycode)) != NULL) {
            continue;
        }
        text[0] = (char)table[key][shift];
        if (key == HID_KEY_ENTER || key == HID_KEY_KEYPAD_ENTER) {
            app_log("\r\n");
        } else if (key == HID_KEY_BACKSPACE) {
            app_log("\b \b");   /* 1文字戻り、空白で消し、また戻る */
        } else if (text[0] >= ' ') {
            app_log(text);
        }
    }
    memcpy(previous, report->keycode, sizeof(report->keycode));
}

/* キーの状態が届いた */
void tuh_hid_report_received_cb(uint8_t daddr, uint8_t idx, const uint8_t *report, uint16_t len)
{
    if (len >= sizeof(hid_keyboard_report_t)) {
        show_keys((const hid_keyboard_report_t *)report, s_previous_keys[daddr - 1]);
    }
    (void)tuh_hid_receive_report(daddr, idx);       /* 次を待つ */
}

/* ---- 待つ間も止めない仕事 ---- */

/* USBメモリの読み出しを待つ間も呼ばれる。ここから一覧の処理 (storage_poll) を呼んではならない */
static void background_poll(void)
{
    if (s_usb_running) {
        tuh_task();             /* USBの出来事があれば処理する。_cb関数はこの中から呼ばれる */
        power_poll();
    }
    blink_poll();
    log_poll();
}

/* ---- USBメモリ ---- */

static uint8_t s_msc_waiting;       /* 一覧をまだ作っていないもの。ビットの番号がアドレス。2台つながっていれば、1台ずつ順に作る */
static uint8_t s_msc_addr;          /* 一覧を作っている相手 */
static bool s_msc_lost;             /* 一覧を作っている間に外れた */
static enum { READ_BUSY, READ_DONE, READ_FAILED } s_read_state;
static uint32_t s_read_id;          /* 時間切れの後に届いた結果を、次の結果と間違えないための番号 */
static uint8_t s_block[FAT_SECTOR_SIZE] __attribute__((aligned(4)));
static unsigned s_listed;

static bool read_done(uint8_t daddr, const tuh_msc_complete_data_t *data)
{
    (void)daddr;
    if (data->user_arg == s_read_id) {
        s_read_state = data->csw->status == MSC_CSW_STATUS_PASSED ? READ_DONE : READ_FAILED;
    }
    return true;
}

/* 1ブロック読む。終わるまで戻らないが、待つ間も他の仕事を続ける。_cb関数の中から呼んではならない */
static bool read_block(uint32_t sector, uint8_t buf[FAT_SECTOR_SIZE])
{
    uint32_t start = board_millis();

    s_read_id++;
    s_read_state = READ_BUSY;
    if (s_msc_lost || !tuh_msc_read10(s_msc_addr, 0, s_block, sector, 1, read_done, s_read_id)) {
        return false;
    }
    while (s_read_state == READ_BUSY) {
        if (s_msc_lost || board_millis() - start >= READ_TIMEOUT_MS) {
            s_read_id++;
            return false;
        }
        background_poll();
    }
    if (s_read_state == READ_FAILED) {
        return false;
    }
    memcpy(buf, s_block, FAT_SECTOR_SIZE);
    return true;
}

/* 一覧は長いので、キーボードの文字やUSBの出来事を表示する分を、入れ物に残す */
static void list_send(const char *text)
{
    while (log_space() < LOG_BUFFER_BYTES / 2) {
        background_poll();
    }
    app_log(text);
}

static bool show_entry(const char *name, uint32_t size, bool is_folder)
{
    line_t line = { .len = 0 };

    if (s_listed == LIST_MAX) {
        list_send("  ...\r\n");
        return false;
    }
    s_listed++;
    add_text(&line, "  ");
    if (is_folder) {
        add_text(&line, "<folder>");
    } else {
        add_number(&line, size, 10, 1);
        add_text(&line, " bytes");
    }
    add_text(&line, "  ");
    add_text(&line, name);
    add_newline(&line);
    list_send(line.text);
    return true;
}

/* つながったUSBメモリがあれば、一覧を作る */
static void storage_poll(void)
{
    static const char *const result_text[] = {
        [FAT_OK]         = "MEMORY: end of list\r\n",
        [FAT_READ_ERROR] = "MEMORY: read error\r\n",
        [FAT_NOT_FAT]    = "MEMORY: not FAT12/16/32\r\n",
    };
    line_t line = { .len = 0 };
    uint32_t blocks, block_size;
    fat_result_t result;
    uint8_t addr = 1;

    if (s_msc_waiting == 0) {
        return;
    }
    while ((s_msc_waiting & (1u << addr)) == 0) {
        addr++;
    }
    s_msc_waiting &= (uint8_t)~(1u << addr);
    s_msc_lost = false;
    s_msc_addr = addr;              /* この後に外れたら、s_msc_lostで分かる */
    blocks = tuh_msc_get_block_count(addr, 0);
    block_size = tuh_msc_get_block_size(addr, 0);
    add_text(&line, "MEMORY: ");
    add_number(&line, (uint32_t)((uint64_t)blocks * block_size / 1000000), 10, 1);
    add_text(&line, " MB");
    add_newline(&line);
    list_send(line.text);

    if (block_size != FAT_SECTOR_SIZE) {
        list_send("MEMORY: block size is not 512\r\n");
        return;
    }
    s_listed = 0;
    board_led_on(ACCESS_LED);
    result = fat_list_root(read_block, show_entry);
    board_led_off(ACCESS_LED);
    /* 途中で外れたときは「USB: removed」が出ているので、読み出しの失敗とは表示しない */
    if (result != FAT_READ_ERROR || !s_msc_lost) {
        list_send(result_text[result]);
    }
}

void tuh_msc_mount_cb(uint8_t daddr)
{
    s_msc_waiting |= (uint8_t)(1u << daddr);    /* 一覧は、この関数の中では作らない。storage_pollが作る */
    device_ready(daddr, "MEMORY: ready\r\n");
}

void tuh_msc_umount_cb(uint8_t daddr)
{
    s_msc_waiting &= (uint8_t)~(1u << daddr);
    if (s_msc_addr == daddr) {
        s_msc_lost = true;          /* 読み出しを待っていれば、やめさせる */
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
    usb_start();
}

/* どの処理も、することがなければすぐ戻る。ここで待つと、USBも含めてすべてが止まる */
void app_loop(void)
{
    background_poll();
    storage_poll();
}
