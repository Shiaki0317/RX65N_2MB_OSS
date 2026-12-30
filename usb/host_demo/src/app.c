/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "fat.h"
#include "queue.h"
#include "tusb.h"
#include "host/usbh_pvt.h"      /* usbh_defer_func */
#include "usb_port.h"

/* ---- 表示する文の組み立て ---- */

#define LINE_BYTES 160          /* 1回に送れる長さ。超えた分は切り捨てる */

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

/* ---- シリアルへの送信 ---- */

#define LOG_QUEUE_LENGTH 16

static QueueHandle_t s_log_queue;

static void log_send(const char *text, TickType_t wait)
{
    char item[LINE_BYTES];

    strncpy(item, text, sizeof(item) - 1);
    item[sizeof(item) - 1] = '\0';
    (void)xQueueSend(s_log_queue, item, wait);
}

/* 送信はlog_taskに任せ、呼んだタスクは待たない。キューが満杯なら捨てる */
void app_log(const char *text)
{
    log_send(text, 0);
}

TASK_MEMORY(log_task, 256);

static void log_task(void *arg)
{
    static char item[LINE_BYTES];

    (void)arg;
    for (;;) {
        if (xQueueReceive(s_log_queue, item, portMAX_DELAY) == pdTRUE) {
            board_uart_puts(item);
        }
    }
}

/* ---- LEDの点滅 ---- */

TASK_MEMORY(blink_task, 256);

static void blink_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        board_led_toggle(BLINK_LEDS);
        xTaskDelayUntil(&last, pdMS_TO_TICKS(BLINK_INTERVAL_MS));
    }
}

/* ---- USB0_1の5V ---- */

TASK_MEMORY(power_task, 256);

/* 5Vを出し、過電流なら止める。スイッチが押されたら入れ直す */
static void power_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    uint8_t stable = 0, previous = 0;
    uint32_t same_ms = 0, over_ms = 0;
    uint32_t wait_ms = SWITCH_POLL_MS;      /* 5Vを出すまでの残り時間。0なら待っていない */
    bool on = false;

    (void)arg;
    for (;;) {
        uint8_t now = board_sw_read() & POWER_SW;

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
        xTaskDelayUntil(&last, pdMS_TO_TICKS(SWITCH_POLL_MS));
    }
}

/* ---- USB ---- */

TASK_MEMORY(usb_task, 768);

static void usb_task(void *arg)
{
    const tusb_rhport_init_t init = {
        .role  = TUSB_ROLE_HOST,
        .speed = TUSB_SPEED_FULL,
    };

    (void)arg;
    if (!usb_port_init()) {
        board_led_on(ERROR_LED);
        app_log("POWER: J16 is not in the host position. Turn off the board and check J7, J16 and USB0_2\r\n");
        vTaskDelete(NULL);
    }
    if (!tusb_init(0, &init)) {
        rtos_fault("tusb_init", 0);
    }
    TASK_START(power_task, POWER_PRIORITY);     /* 5Vは、機器を受け入れる準備ができてから出す */
    for (;;) {
        tuh_task();             /* USBの出来事を待って処理する。下の_cb関数はこの中から呼ばれる */
    }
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

/* ---- USBメモリ ---- */

/* 一覧を作る間は読み出しを何度も待つ。usb_taskで待つとUSBが止まるため、別のタスクで行う */
TASK_MEMORY(storage_task, 512);
static TaskHandle_t s_storage_task;

#define NOTIFY_DONE             0x01
#define NOTIFY_FAILED           0x02
#define NOTIFY_MOUNTED(daddr)   (0x04u << (daddr))      /* 2台つながっていれば、1台ずつ順に一覧を作る */

static volatile uint8_t s_msc_connected;            /* つながっているUSBメモリ。ビットの番号がアドレス */
static volatile uint8_t s_msc_addr;                 /* 一覧を作っている相手 */
static volatile bool s_msc_lost;                    /* 一覧を作っている間に外れた */
static uint8_t s_block[FAT_SECTOR_SIZE] __attribute__((aligned(4)));
static uint32_t s_block_number;
static volatile uint32_t s_read_id;                 /* 時間切れの後に届いた結果を、次の結果と間違えないための番号 */
static unsigned s_listed;

static bool read_done(uint8_t daddr, const tuh_msc_complete_data_t *data)
{
    (void)daddr;
    if (data->user_arg == s_read_id) {
        xTaskNotify(s_storage_task, data->csw->status == MSC_CSW_STATUS_PASSED ? NOTIFY_DONE : NOTIFY_FAILED, eSetBits);
    }
    return true;
}

/* TinyUSBの読み出しは、usb_taskの中から頼む決まりになっている */
static void read_start(void *arg)
{
    (void)arg;
    if (s_msc_lost || !tuh_msc_read10(s_msc_addr, 0, s_block, s_block_number, 1, read_done, s_read_id)) {
        xTaskNotify(s_storage_task, NOTIFY_FAILED, eSetBits);
    }
}

static bool read_block(uint32_t sector, uint8_t buf[FAT_SECTOR_SIZE])
{
    uint32_t bits = 0;

    (void)ulTaskNotifyValueClear(NULL, NOTIFY_DONE | NOTIFY_FAILED);
    s_read_id++;
    s_block_number = sector;
    usbh_defer_func(read_start, NULL, false);
    while ((bits & (NOTIFY_DONE | NOTIFY_FAILED)) == 0) {
        if (xTaskNotifyWait(0, NOTIFY_DONE | NOTIFY_FAILED, &bits, pdMS_TO_TICKS(READ_TIMEOUT_MS)) != pdTRUE) {
            s_read_id++;
            return false;
        }
    }
    if ((bits & NOTIFY_FAILED) != 0) {
        return false;
    }
    memcpy(buf, s_block, FAT_SECTOR_SIZE);
    return true;
}

/* 一覧は長いので、キーボードの文字やUSBの出来事を表示する分をキューに残す */
static void list_send(const char *text)
{
    while (uxQueueSpacesAvailable(s_log_queue) <= LOG_QUEUE_LENGTH / 2) {
        vTaskDelay(1);
    }
    log_send(text, portMAX_DELAY);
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

static void storage_task(void *arg)
{
    static const char *const result_text[] = {
        [FAT_OK]         = "MEMORY: end of list\r\n",
        [FAT_READ_ERROR] = "MEMORY: read error\r\n",
        [FAT_NOT_FAT]    = "MEMORY: not FAT12/16/32\r\n",
    };
    (void)arg;
    for (;;) {
        line_t line = { .len = 0 };
        uint32_t blocks, block_size;
        fat_result_t result;
        uint8_t addr = 1;

        /* 前の一覧を作っている間につながったものがあれば、待たずに進む */
        while ((ulTaskNotifyValueClear(NULL, NOTIFY_MOUNTED(addr)) & NOTIFY_MOUNTED(addr)) == 0) {
            if (++addr > CFG_TUH_DEVICE_MAX) {
                addr = 1;
                xTaskNotifyWait(0, 0, NULL, portMAX_DELAY);
            }
        }
        s_msc_lost = false;
        s_msc_addr = addr;          /* この後に外れたら、s_msc_lostで分かる */
        if ((s_msc_connected & (1u << addr)) == 0) {
            continue;
        }
        blocks = tuh_msc_get_block_count(addr, 0);
        block_size = tuh_msc_get_block_size(addr, 0);
        add_text(&line, "MEMORY: ");
        add_number(&line, (uint32_t)((uint64_t)blocks * block_size / 1000000), 10, 1);
        add_text(&line, " MB");
        add_newline(&line);
        list_send(line.text);

        if (block_size != FAT_SECTOR_SIZE) {
            list_send("MEMORY: block size is not 512\r\n");
            continue;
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
}

void tuh_msc_mount_cb(uint8_t daddr)
{
    s_msc_connected |= (uint8_t)(1u << daddr);
    device_ready(daddr, "MEMORY: ready\r\n");
    xTaskNotify(s_storage_task, NOTIFY_MOUNTED(daddr), eSetBits);
}

void tuh_msc_umount_cb(uint8_t daddr)
{
    s_msc_connected &= (uint8_t)~(1u << daddr);
    if (s_msc_addr == daddr) {
        s_msc_lost = true;
        xTaskNotify(s_storage_task, NOTIFY_FAILED, eSetBits);   /* 読み出しを待っていれば、やめさせる */
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    static StaticQueue_t queue;
    static uint8_t buffer[LOG_QUEUE_LENGTH * LINE_BYTES];

    s_log_queue = xQueueCreateStatic(LOG_QUEUE_LENGTH, LINE_BYTES, buffer, &queue);
    app_log(STARTUP_MESSAGE);

    TASK_START(blink_task, BLINK_PRIORITY);
    s_storage_task = TASK_START(storage_task, STORAGE_PRIORITY);
    TASK_START(usb_task, USB_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
