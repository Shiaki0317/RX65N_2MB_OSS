/* アプリ本体。自分の処理はこのファイルに書く */
#include <string.h>
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "disk.h"
#include "log.h"
#include "tusb.h"
#include "usb_port.h"

/* ---- LEDの点滅 ---- */

static void blink_poll(void)
{
    static uint32_t last;

    if (board_every(&last, BLINK_INTERVAL_MS)) {
        board_led_toggle(BLINK_LEDS);
    }
}

/* ---- USB (USBメモリ) ---- */

static void usb_start(void)
{
    const tusb_rhport_init_t init = {
        .role  = TUSB_ROLE_DEVICE,
        .speed = TUSB_SPEED_FULL,
    };

    usb_port_init();
    if (!tusb_init(0, &init)) {
        app_fault("tusb_init", 0);
    }
}

/* ---- ディスク ---- */

static enum {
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

static bool s_access;           /* 読み書きのLEDを点けている */
static uint32_t s_access_ms;    /* 最後に読み書きした時刻 */

static void access_begin(void)
{
    s_access = true;
    s_access_ms = board_millis();
    board_led_on(ACCESS_LED);
}

/* 1回の読み書きは数msで終わって見えないため、最後の読み書きからしばらく点けておく */
static void access_poll(void)
{
    if (s_access && board_millis() - s_access_ms >= ACCESS_LED_MS) {
        s_access = false;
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
    access_begin();
    return disk_read(lba, offset, buffer, bufsize) ? (int32_t)bufsize : TUD_MSC_RET_ERROR;
}

/* PCが書く */
int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize)
{
    (void)lun;
    access_begin();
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

/* 取り出した後にスイッチが押されたら、ディスクを入れ直す。PCは約2秒ごとに確かめに来るので、そこで気付く */
static void switch_poll(void)
{
    static uint32_t last, same_ms;
    static uint8_t stable, previous;
    uint8_t now;

    if (!board_every(&last, SWITCH_POLL_MS)) {
        return;
    }
    now = board_sw_read() & LOAD_SW;
    same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
    previous = now;
    if (now != stable && same_ms >= SWITCH_DEBOUNCE_MS) {
        stable = now;
        if (stable && tud_mounted() && s_disk_state == DISK_EJECTED) {
            disk_load();
        }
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

/* ---- 登録 ---- */

void app_init(void)
{
    app_log(STARTUP_MESSAGE);
    board_led_on(BLINK_LEDS);
    disk_format();
    usb_start();
}

/* どの処理も、することがなければすぐ戻る。ここで待つと、USBも含めてすべてが止まる */
void app_loop(void)
{
    tud_task();                 /* USBの出来事があれば処理する。上の_cb関数はこの中から呼ばれる */
    access_poll();
    switch_poll();
    blink_poll();
    log_poll();
}
