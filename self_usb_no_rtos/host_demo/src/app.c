/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "fat.h"
#include "log.h"
#include "usb_host.h"
#include "usb_host_hid.h"
#include "usb_host_msc.h"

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
            usb_host_power(false);
            on = false;
            wait_ms = POWER_OFF_MS;
            app_log("POWER: off\r\n");
        }
    }

    if (wait_ms > 0) {
        wait_ms -= SWITCH_POLL_MS;
        if (wait_ms == 0) {
            usb_host_power(true);
            on = true;
            over_ms = 0;
            board_led_off(ERROR_LED);
            app_log("POWER: on\r\n");
        }
    } else if (on) {
        over_ms = usb_host_overcurrent() ? over_ms + SWITCH_POLL_MS : 0;
        if (over_ms >= OVERCURRENT_MS) {
            usb_host_power(false);
            on = false;
            board_led_on(ERROR_LED);
            app_log("POWER: overcurrent, stopped. Unplug the device and press SW1\r\n");
        }
    }

    if (usb_host_bus_stopped() && on) {
        usb_host_power(false);       /* 機器の状態も分からないので、5Vを入れ直して最初から始める */
        on = false;
        wait_ms = POWER_OFF_MS;
        app_log("USB: bus stopped, restarting\r\n");
    }
}

/* ---- USB ---- */

static bool s_usb_running;      /* falseなら、ジャンパの誤りで何もしない */
static void storage_removed(uint8_t addr);

static uint8_t s_ready_devices; /* 使える機器。ビットの番号がアドレス */

static void log_device(const char *what, uint16_t vid, uint16_t pid, bool is_hub)
{
    line_t line = { .len = 0 };

    add_text(&line, what);
    add_number(&line, vid, 16, 4);
    add_text(&line, ":");
    add_number(&line, pid, 16, 4);
    if (is_hub) {
        add_text(&line, " (hub)");
    }
    add_newline(&line);
    app_log(line.text);
}

/* 機器が名乗った。使えるかどうかは、この後で決まる */
static void on_found(uint8_t addr, uint16_t vid, uint16_t pid, bool is_hub)
{
    (void)addr;
    log_device("USB: found ", vid, pid, is_hub);
}

static void on_unusable(usb_unusable_t reason)
{
    static const char *const text[] = {
        [USB_UNUSABLE_KIND]   = "USB: not a keyboard or a USB memory\r\n",
        [USB_UNUSABLE_SILENT] = "USB: no response\r\n",
        [USB_UNUSABLE_FULL]   = "USB: too many devices\r\n",
    };
    app_log(text[reason]);
}

/* 抜かれた */
static void on_removed(uint8_t addr, uint16_t vid, uint16_t pid)
{
    s_ready_devices &= (uint8_t)~(1u << addr);
    if (s_ready_devices == 0) {
        board_led_off(USB_LED);
    }
    storage_removed(addr);
    log_device("USB: removed ", vid, pid, false);
}

static void device_ready(uint8_t addr, const char *text)
{
    s_ready_devices |= (uint8_t)(1u << addr);
    board_led_on(USB_LED);
    app_log(text);
}

/* ---- キーボード ---- */

static uint8_t s_previous_keys[USB_HOST_DEVICE_MAX][6];     /* 機器ごとに覚える */

static void on_keyboard(uint8_t addr)
{
    memset(s_previous_keys[addr - 1], 0, sizeof(s_previous_keys[0]));
    device_ready(addr, "KEYBOARD: ready\r\n");
}

/* キーの状態が届いた。新しく押されたキーを、文字にして送る。配列は英語キーボード */
static void on_keys(uint8_t addr, const usb_hid_keyboard_t *report)
{
    uint8_t *previous = s_previous_keys[addr - 1];
    bool shift = (report->modifiers & USB_KEY_SHIFT_MASK) != 0;

    if (report->keys[0] == 0x01) {
        return;                 /* 同時に押しすぎて、キーボードが判別できない */
    }
    for (unsigned i = 0; i < sizeof(report->keys); i++) {
        uint8_t key = report->keys[i];
        char text[] = { usb_host_key_char(key, shift), '\0' };

        if (text[0] == '\0' || memchr(previous, key, sizeof(report->keys)) != NULL) {
            continue;
        }
        if (text[0] == '\r') {
            app_log("\r\n");
        } else if (text[0] == '\b') {
            app_log("\b \b");   /* 1文字戻り、空白で消し、また戻る */
        } else if (text[0] >= ' ') {
            app_log(text);
        }
    }
    memcpy(previous, report->keys, sizeof(report->keys));
}

/* ---- 待つ間も止めない仕事 ---- */

/* USBメモリの読み出しを待つ間も呼ばれる。ここから一覧の処理 (storage_poll) を呼んではならない */
static void background_poll(void)
{
    if (s_usb_running) {
        usb_host_poll(board_millis());  /* on_で始まる関数は、この中から呼ばれる */
        power_poll();
    }
    blink_poll();
    log_poll();
}

/* ---- USBメモリ ---- */

static uint8_t s_msc_waiting;       /* 一覧をまだ作っていないもの。ビットの番号がアドレス。2台つながっていれば、1台ずつ順に作る */
static uint8_t s_msc_addr;          /* 一覧を作っている相手 */
static bool s_msc_lost;             /* 一覧を作っている間に外れた */
static enum { READ_BUSY, READ_OK, READ_FAILED } s_read_state;
static unsigned s_listed;

static void on_memory(uint8_t addr)
{
    s_msc_waiting |= (uint8_t)(1u << addr);     /* 一覧は、この関数の中では作らない。storage_pollが作る */
    device_ready(addr, "MEMORY: ready\r\n");
}

static void on_memory_read(uint8_t addr, bool ok)
{
    (void)addr;
    s_read_state = ok ? READ_OK : READ_FAILED;
}

static void storage_removed(uint8_t addr)
{
    s_msc_waiting &= (uint8_t)~(1u << addr);
    if (s_msc_addr == addr) {
        s_msc_lost = true;
    }
}

/* 1ブロック読む。終わるまで戻らないが、待つ間も他の仕事を続ける。on_で始まる関数の中から呼んではならない。
 * 途中で外れたときも、時間がかかりすぎたときも、必ずon_memory_readが呼ばれる */
static bool read_block(uint32_t sector, uint8_t buf[FAT_SECTOR_SIZE])
{
    s_read_state = READ_BUSY;
    if (s_msc_lost || !usb_host_msc_read(s_msc_addr, sector, buf)) {
        return false;
    }
    while (s_read_state == READ_BUSY) {
        background_poll();
    }
    return s_read_state == READ_OK;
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
    if (!usb_host_msc_size(addr, &blocks, &block_size)) {
        return;
    }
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

/* ---- 登録 ---- */

static const usb_host_app_t s_usb_callbacks = {
    .on_found       = on_found,
    .on_unusable    = on_unusable,
    .on_removed     = on_removed,
    .on_keyboard    = on_keyboard,
    .on_keys        = on_keys,
    .on_memory      = on_memory,
    .on_memory_read = on_memory_read,
};

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
    s_usb_running = usb_host_init(&s_usb_callbacks);    /* 5Vは、機器を受け入れる準備ができてから、power_pollが出す */
    if (!s_usb_running) {
        board_led_on(ERROR_LED);
        app_log("POWER: J16 is not in the host position. Turn off the board and check J7, J16 and USB0_2\r\n");
    }
}

/* どの処理も、することがなければすぐ戻る。ここで待つと、USBも含めてすべてが止まる */
void app_loop(void)
{
    background_poll();
    storage_poll();
}
