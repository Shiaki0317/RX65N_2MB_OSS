/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "fat.h"
#include "queue.h"
#include "usb_host.h"
#include "usb_host_hid.h"
#include "usb_host_msc.h"
#include "usb_host_rtos.h"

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
        xTaskDelayUntil(&last, pdMS_TO_TICKS(SWITCH_POLL_MS));
    }
}

/* ---- USB ---- */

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

/* ---- USBメモリ ---- */

/* 一覧を作る間は読み出しを何度も待つ。usb_taskで待つとUSBが止まるため、別のタスクで行う */
TASK_MEMORY(storage_task, 512);
static TaskHandle_t s_storage_task;

#define NOTIFY_READ_OK          0x01
#define NOTIFY_READ_FAILED      0x02
#define NOTIFY_READY(addr)      (0x04u << (addr))       /* 2台つながっていれば、1台ずつ順に一覧を作る */

static volatile uint8_t s_msc_addr;                 /* 一覧を作っている相手 */
static volatile bool s_msc_lost;                    /* 一覧を作っている間に外れた */
static unsigned s_listed;

static void on_memory(uint8_t addr)
{
    device_ready(addr, "MEMORY: ready\r\n");
    xTaskNotify(s_storage_task, NOTIFY_READY(addr), eSetBits);
}

static void on_memory_read(uint8_t addr, bool ok)
{
    (void)addr;
    xTaskNotify(s_storage_task, ok ? NOTIFY_READ_OK : NOTIFY_READ_FAILED, eSetBits);
}

static void storage_removed(uint8_t addr)
{
    if (s_msc_addr == addr) {
        s_msc_lost = true;
    }
}

/* 1ブロック読む。途中で外れたときも、時間がかかりすぎたときも、必ずon_memory_readが呼ばれる */
static bool read_block(uint32_t sector, uint8_t buf[FAT_SECTOR_SIZE])
{
    uint32_t bits = 0;

    if (s_msc_lost || !usb_host_msc_read(s_msc_addr, sector, buf)) {
        return false;
    }
    while ((bits & (NOTIFY_READ_OK | NOTIFY_READ_FAILED)) == 0) {
        (void)xTaskNotifyWait(0, NOTIFY_READ_OK | NOTIFY_READ_FAILED, &bits, portMAX_DELAY);
    }
    return (bits & NOTIFY_READ_OK) != 0;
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
        while ((ulTaskNotifyValueClear(NULL, NOTIFY_READY(addr)) & NOTIFY_READY(addr)) == 0) {
            if (++addr > USB_HOST_DEVICE_MAX) {
                addr = 1;
                xTaskNotifyWait(0, 0, NULL, portMAX_DELAY);
            }
        }
        s_msc_lost = false;
        s_msc_addr = addr;          /* この後に外れたら、s_msc_lostで分かる */
        if (!usb_host_msc_size(addr, &blocks, &block_size)) {
            continue;               /* もう外れている */
        }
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

/* ---- USBのタスク ---- */

static const usb_host_app_t s_usb_callbacks = {
    .on_found       = on_found,
    .on_unusable    = on_unusable,
    .on_removed     = on_removed,
    .on_keyboard    = on_keyboard,
    .on_keys        = on_keys,
    .on_memory      = on_memory,
    .on_memory_read = on_memory_read,
};

TASK_MEMORY(usb_task, 512);

static void usb_task(void *arg)
{
    (void)arg;
    if (!usb_host_init(&s_usb_callbacks)) {
        board_led_on(ERROR_LED);
        app_log("POWER: J16 is not in the host position. Turn off the board and check J7, J16 and USB0_2\r\n");
        vTaskDelete(NULL);
    }
    TASK_START(power_task, POWER_PRIORITY);     /* 5Vは、機器を受け入れる準備ができてから出す */
    for (;;) {
        usb_host_poll(xTaskGetTickCount());     /* 上のon_で始まる関数は、この中から呼ばれる */
        usb_host_wait(pdMS_TO_TICKS(USB_POLL_MS));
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
