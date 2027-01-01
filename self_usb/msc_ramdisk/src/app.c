/* アプリ本体。自分の処理はこのファイルに書く */
#include "app.h"
#include "app_config.h"
#include "board.h"
#include "disk.h"
#include "queue.h"
#include "usb_descriptors.h"
#include "usb_msc.h"
#include "usb_rtos.h"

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

/* ---- USBメモリ ---- */

static volatile uint32_t s_accesses;        /* PCが読み書きした回数 */

/* PCが読み書きするときに、割り込みの中から呼ばれる */
static bool read_block(uint32_t block, uint32_t offset, void *buf, uint32_t size)
{
    s_accesses++;
    return disk_read(block, offset, buf, size);
}

static bool write_block(uint32_t block, uint32_t offset, const void *buf, uint32_t size)
{
    s_accesses++;
    return disk_write(block, offset, buf, size);
}

static const usb_msc_disk_t s_disk = {
    .vendor      = "RX65N",
    .product     = "RAM Disk",
    .revision    = "1.0",
    .block_count = DISK_BLOCK_COUNT,
    .read        = read_block,
    .write       = write_block,
};

/* 接続と、PCでの「取り出し」を見張る */
static void state_update(void)
{
    static bool mounted, ejected;
    bool now_ejected = usb_msc_is_ejected();    /* 切断と重なっても取り違えないよう、状態より先に読む */
    usb_state_t state = usb_device_state();
    bool now = state == USB_CONFIGURED || state == USB_SUSPENDED;

    if (now != mounted) {
        app_log(now ? "USB: mounted\r\n" : "USB: unmounted\r\n");
        ejected = false;                        /* 接続をやり直すと、ディスクは入った状態に戻る */
    } else if (now && now_ejected != ejected) {
        app_log(now_ejected ? "DISK: ejected\r\n" : "DISK: loaded\r\n");
        ejected = now_ejected;
    }
    mounted = now;
    if (mounted && !ejected) {
        board_led_on(USB_LED);
    } else {
        board_led_off(USB_LED);                 /* 抜いてよい目印 */
    }
}

/* 1回の読み書きは数msで終わって見えないため、最後の読み書きからしばらく点けておく */
static void access_update(void)
{
    static uint32_t seen, idle_ms = ACCESS_LED_MS;
    uint32_t now = s_accesses;

    idle_ms = (now == seen) ? idle_ms + SWITCH_POLL_MS : 0;
    seen = now;
    if (idle_ms < ACCESS_LED_MS) {
        board_led_on(ACCESS_LED);
    } else {
        board_led_off(ACCESS_LED);
        idle_ms = ACCESS_LED_MS;
    }
}

/* 取り出した後にスイッチが押されたら、ディスクを入れ直す。PCは約2秒ごとに確かめに来るので、そこで気付く */
static void switch_update(void)
{
    static uint32_t same_ms;
    static uint8_t stable, previous;
    uint8_t now = board_sw_read() & LOAD_SW;

    same_ms = (now == previous) ? same_ms + SWITCH_POLL_MS : 0;
    previous = now;
    if (now != stable && same_ms >= SWITCH_DEBOUNCE_MS) {
        stable = now;
        if (stable) {
            usb_msc_load();                     /* 取り出していなければ、何も起きない */
        }
    }
}

/* 5msごとに呼ぶ */
static void disk_update(void)
{
    state_update();
    access_update();
    switch_update();
}

TASK_MEMORY(disk_task, 256);

static void disk_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        disk_update();
        xTaskDelayUntil(&last, pdMS_TO_TICKS(SWITCH_POLL_MS));
    }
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
    usb_msc_init(&s_disk);
    /* USB割り込みは、スケジューラが動き始めるまで待たされる */
    if (!usb_device_init(&usb_descriptors, &usb_msc_class)) {
        rtos_fault("usb_device_init", 0);
    }
    TASK_START(blink_task, BLINK_PRIORITY);
    TASK_START(disk_task, DISK_PRIORITY);
    TASK_START(log_task, LOG_PRIORITY);
}
