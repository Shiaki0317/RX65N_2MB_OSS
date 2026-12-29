/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "disk.h"
#include "queue.h"
#include "tusb.h"
#include "usb_port.h"

#define LOG_QUEUE_LENGTH 8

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

/* ---- USB (USBメモリ) ---- */

TASK_MEMORY(usb_task, 512);

static void usb_task(void *arg)
{
    const tusb_rhport_init_t init = {
        .role  = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };

    (void)arg;
    usb_port_init();
    if (!tusb_init(0, &init)) {
        rtos_fault("tusb_init", 0);
    }
    for (;;) {
        tud_task();             /* USBの出来事を待って処理する。下の_cb関数はこの中から呼ばれる */
    }
}

/* ---- ディスク ---- */

static volatile enum {
    DISK_READY,                 /* 使える */
    DISK_EJECTED,               /* PCで「取り出し」をした。ディスクなしとして答える */
    DISK_LOADED,                /* 入れ直した。PCに「入れ替わった」と1回伝えるとDISK_READYになる */
} s_disk_state;

static void disk_load(void)
{
    s_disk_state = DISK_LOADED;
    board_led_on(USB_LED);
    app_log("DISK: loaded\r\n");
}

static void disk_eject(void)
{
    s_disk_state = DISK_EJECTED;
    board_led_off(USB_LED);     /* 抜いてよい目印。USBの接続は続いている */
    app_log("DISK: ejected\r\n");
}

TASK_MEMORY(access_task, 256);
static TaskHandle_t s_access_task;

/* 読み書きの間LEDを点灯する。1回は数msで終わって見えないため、最後の読み書きからしばらく点けておく */
static void access_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        board_led_on(ACCESS_LED);
        while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ACCESS_LED_MS)) != 0) { }
        board_led_off(ACCESS_LED);
    }
}

/* 以下のtud_msc_は、PCから要求されたときにTinyUSBが呼び出す。lunはディスクの番号で、1つだけなので使わない */

/* PCに見せる製品名。余りは空白で埋める */
uint32_t tud_msc_inquiry2_cb(uint8_t lun, scsi_inquiry_resp_t *resp, uint32_t bufsize)
{
    (void)lun;
    (void)bufsize;
    memcpy(resp->vendor_id, "RX65N   ", 8);
    memcpy(resp->product_id, "RAM Disk        ", 16);
    memcpy(resp->product_rev, "1.0 ", 4);
    return sizeof(*resp);
}

/* 使える状態か。PCが定期的に聞いてくる */
bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    switch (s_disk_state) {
    case DISK_EJECTED:
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);      /* ディスクが入っていない */
        return false;
    case DISK_LOADED:
        s_disk_state = DISK_READY;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00); /* ディスクが入れ替わった */
        return false;
    default:
        return true;
    }
}

/* ディスクの大きさ */
void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size)
{
    (void)lun;
    *block_count = (s_disk_state == DISK_EJECTED) ? 0 : DISK_BLOCK_COUNT;
    *block_size = DISK_BLOCK_SIZE;
}

/* PCで「取り出し」をした、または入れ直した */
bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)lun;
    (void)power_condition;
    if (load_eject && start && s_disk_state == DISK_EJECTED) {
        disk_load();
    } else if (load_eject && !start && s_disk_state != DISK_EJECTED) {
        disk_eject();
    }
    return true;
}

/* PCが読む。負の数を返すと、PCに読み取りエラーと伝わる */
int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize)
{
    (void)lun;
    xTaskNotifyGive(s_access_task);
    return disk_read(lba, offset, buffer, bufsize) ? (int32_t)bufsize : TUD_MSC_RET_ERROR;
}

/* PCが書く */
int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize)
{
    (void)lun;
    xTaskNotifyGive(s_access_task);
    return disk_write(lba, offset, buffer, bufsize) ? (int32_t)bufsize : TUD_MSC_RET_ERROR;
}

/* TinyUSBが処理しない命令 */
int32_t tud_msc_scsi_cb(uint8_t lun, const uint8_t scsi_cmd[16], void *buffer, uint16_t bufsize)
{
    (void)buffer;
    (void)bufsize;
    if (scsi_cmd[0] == 0x35) {              /* SYNCHRONIZE CACHE: すぐRAMに書いているので、することがない */
        return 0;
    }
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);     /* 対応していない命令 */
    return -1;
}

/* ---- スイッチ ---- */

TASK_MEMORY(switch_task, 256);

/* 取り出した後にスイッチが押されたら、ディスクを入れ直す。PCは約2秒ごとに確かめに来るので、そこで気付く */
static void switch_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    uint8_t stable = 0, previous = 0;
    uint32_t same_ms = 0;

    (void)arg;
    for (;;) {
        uint8_t now = board_sw_read() & LOAD_SW;

        same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
        previous = now;
        if (now != stable && same_ms >= SWITCH_DEBOUNCE_MS) {
            stable = now;
            if (stable && tud_mounted() && s_disk_state == DISK_EJECTED) {
                disk_load();
            }
        }
        xTaskDelayUntil(&last, pdMS_TO_TICKS(SWITCH_POLL_MS));
    }
}

/* ---- 接続と切断 ---- */

/* PCに認識された */
void tud_mount_cb(void)
{
    s_disk_state = DISK_READY;
    board_led_on(USB_LED);
    app_log("USB: mounted\r\n");
}

/* 切断された */
void tud_umount_cb(void)
{
    board_led_off(USB_LED);
    app_log("USB: unmounted\r\n");
}

/* ---- シリアルへの送信 ---- */

static QueueHandle_t s_log_queue;

/* 送信はlog_taskに任せ、呼んだタスクは待たない。キューが満杯なら捨てる */
void app_log(const char *text)
{
    (void)xQueueSend(s_log_queue, &text, 0);
}

TASK_MEMORY(log_task, 256);

static void log_task(void *arg)
{
    const char *text;

    (void)arg;
    for (;;) {
        if (xQueueReceive(s_log_queue, &text, portMAX_DELAY) == pdTRUE) {
            board_uart_puts(text);
        }
    }
}

/* ---- 登録 ---- */

void app_init(void)
{
    static StaticQueue_t queue;
    static uint8_t buffer[LOG_QUEUE_LENGTH * sizeof(const char *)];

    s_log_queue = xQueueCreateStatic(LOG_QUEUE_LENGTH, sizeof(const char *), buffer, &queue);
    app_log(STARTUP_MESSAGE);
    disk_format();

    TASK_START(blink_task, BLINK_PRIORITY);
    s_access_task = TASK_START(access_task, ACCESS_PRIORITY);
    TASK_START(usb_task, USB_PRIORITY);
    TASK_START(switch_task, SWITCH_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
