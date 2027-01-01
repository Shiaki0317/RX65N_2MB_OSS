/* USBホストに共通の処理。レジスタにもRTOSにも触らないので、PCの上でも試験できる (tests/host_test.c) */
#include <string.h>
#include "usb_host.h"
#include "usb_os.h"

#define DEBOUNCE_MS     100u            /* 挿した直後は接点が揺れるので、落ち着くまで待つ */
#define RESET_MS        50u
#define RECOVERY_MS     20u             /* リセットや番号の割り当ての後、機器が準備する時間 */
#define TRIES           3u

typedef struct {
    bool        found;                  /* アプリに知らせた */
    bool        used;
    uint8_t     hub_port;               /* ハブの何番につながっているか。0ならコネクタに直接 */
    uint8_t     ep0_size;
    uint16_t    vid, pid;
} device_t;

static const usb_host_class_t *const s_classes[] = { &usb_host_hid_class, &usb_host_msc_class };
#define CLASS_COUNT (sizeof(s_classes) / sizeof(s_classes[0]))

const usb_host_app_t *usb_host_app;
static device_t  s_device[USB_HOST_HUB_ADDRESS + 1];    /* 番号はアドレス。0は、番号を割り当てる前の機器 */
static uint32_t  s_now;
static volatile bool s_attached;        /* コネクタに何かつながっている */
static volatile bool s_detached;        /* 抜けた。片付けはusb_host_pollで行う */
static volatile bool s_stopped;

static usb_transfer_t *s_request;       /* 途中の要求。要求を送る口は、全部の機器で1つだけ */
static uint32_t  s_request_ms;

/* ---- 割り込みの中から呼ばれる ---- */

void usb_host_on_port(bool attached)
{
    s_attached = attached;
    if (!attached) {
        s_detached = true;
    }
    usb_os_notify(USB_EVENT_STATE);
}

/* ---- 転送 ---- */

uint32_t usb_host_now(void)
{
    return s_now;
}

bool usb_host_request(usb_transfer_t *t, uint8_t addr, uint8_t type, uint8_t request, uint16_t value,
                      uint16_t index, uint16_t length, void *buf)
{
    usb_setup_t setup = { type, request, value, index, length };

    if (s_request != NULL && s_request->result == USB_BUSY) {
        return false;
    }
    s_request = t;
    s_request_ms = s_now;
    uint32_t key = usb_os_lock();
    usb_host_hw_control(t, addr, s_device[addr].ep0_size, &setup, buf);
    usb_os_unlock(key);
    return true;
}

static void request_poll(void)
{
    if (s_request == NULL) {
        return;
    }
    if (s_request->result == USB_BUSY && s_now - s_request_ms >= USB_HOST_TIMEOUT_MS) {
        uint32_t key = usb_os_lock();
        usb_host_hw_control_abort(USB_ERROR);
        usb_os_unlock(key);
    }
    if (s_request->result != USB_BUSY) {
        s_request = NULL;               /* tは頼んだ側のものなので、終わったら覚えておかない */
    }
}

uint8_t usb_host_open_endpoint(uint8_t addr, const uint8_t *desc)
{
    uint32_t key = usb_os_lock();
    uint8_t pipe = usb_host_hw_open(addr, desc[2], desc[3] & 3u, (uint16_t)((desc[4] | desc[5] << 8) & 0x7FF), desc[6]);

    usb_os_unlock(key);
    return pipe;
}

void usb_host_transfer(usb_transfer_t *t, uint8_t pipe, void *buf, size_t len)
{
    uint32_t key = usb_os_lock();

    usb_host_hw_start(t, pipe, buf, len);
    usb_os_unlock(key);
}

void usb_host_abort(uint8_t pipe)
{
    uint32_t key = usb_os_lock();

    usb_host_hw_abort(pipe, USB_ERROR);
    usb_os_unlock(key);
}

void usb_host_clear_toggle(uint8_t pipe)
{
    uint32_t key = usb_os_lock();

    usb_host_hw_clear_toggle(pipe);
    usb_os_unlock(key);
}

/* ---- 構成記述子を読む ---- */

/* 次の記述子。終わりか、長さがおかしければNULL */
static const uint8_t *next_descriptor(const uint8_t *config, size_t len, const uint8_t *p)
{
    const uint8_t *end = config + len;

    p = p == NULL ? config : p + p[0];
    return (end - p >= 2 && p[0] >= 2 && p[0] <= end - p) ? p : NULL;
}

const uint8_t *usb_host_find_interface(const uint8_t *config, size_t len, uint8_t class_code, uint8_t subclass,
                                       uint8_t protocol)
{
    for (const uint8_t *p = NULL; (p = next_descriptor(config, len, p)) != NULL; ) {
        if (p[1] == USB_DESC_INTERFACE && p[0] >= 9 && p[3] == 0 && p[5] == class_code && p[6] == subclass &&
            p[7] == protocol) {
            return p;
        }
    }
    return NULL;
}

const uint8_t *usb_host_find_endpoint(const uint8_t *config, size_t len, const uint8_t *interface, uint8_t type,
                                      uint8_t direction)
{
    for (const uint8_t *p = interface; (p = next_descriptor(config, len, p)) != NULL; ) {
        if (p[1] == USB_DESC_INTERFACE) {
            break;                      /* 次のインターフェースに入った */
        }
        if (p[1] == USB_DESC_ENDPOINT && p[0] >= 7 && (p[3] & 3u) == type && (p[2] & USB_DIR_IN) == direction) {
            return p;
        }
    }
    return NULL;
}

/* ---- 機器の一覧 ---- */

uint8_t usb_host_device_at(uint8_t hub_port)
{
    for (uint8_t i = 1; i <= USB_HOST_DEVICE_MAX; i++) {
        if (s_device[i].used && s_device[i].hub_port == hub_port) {
            return i;
        }
    }
    return 0;
}

static uint8_t free_address(bool is_hub, uint8_t hub_port)
{
    if (is_hub && hub_port == 0) {
        return USB_HOST_HUB_ADDRESS;    /* ハブの先のハブは、普通の機器として数え、使えないと知らせる */
    }
    for (uint8_t i = 1; i <= USB_HOST_DEVICE_MAX; i++) {
        if (!s_device[i].used) {
            return i;
        }
    }
    return 0;
}

void usb_host_remove(uint8_t addr)
{
    device_t d = s_device[addr];

    if (addr == 0 || !d.used) {
        return;
    }
    uint32_t key = usb_os_lock();
    usb_host_hw_close(addr);
    usb_os_unlock(key);
    for (unsigned i = 0; i < CLASS_COUNT; i++) {
        s_classes[i]->close(addr);
    }
    s_device[addr] = (device_t){ 0 };
    if (d.found) {
        usb_host_app->on_removed(addr, d.vid, d.pid);
    }
}

/* ---- 認識 ---- */

static struct {
    co_t     co;
    usb_transfer_t t;
    usb_enum_result_t result;
    uint32_t start_ms;
    uint8_t  addr;
    bool     is_hub;
    uint16_t length;
} s_enum;

static uint8_t s_config[USB_HOST_CONFIG_MAX];

usb_enum_result_t usb_host_enumerate_result(void)
{
    return s_enum.result;
}

/* 機器が名乗った内容を覚え、アプリに知らせる */
static void device_found(uint8_t addr, const uint8_t *desc)
{
    device_t *d = &s_device[addr];

    d->vid = (uint16_t)(desc[8] | desc[9] << 8);
    d->pid = (uint16_t)(desc[10] | desc[11] << 8);
    d->found = true;
    usb_host_app->on_found(addr, d->vid, d->pid, s_enum.is_hub);
}

static void open_classes(uint8_t addr, size_t len)
{
    bool usable = false;

    if (addr == USB_HOST_HUB_ADDRESS) {
        usb_host_hub_open(s_config, len);
        return;
    }
    for (unsigned i = 0; i < CLASS_COUNT; i++) {
        usable = s_classes[i]->open(addr, s_config, len) || usable;
    }
    if (!usable) {
        usb_host_app->on_unusable(USB_UNUSABLE_KIND);
    }
}

static void set_speed(uint8_t addr, usb_speed_t speed)
{
    uint32_t key = usb_os_lock();

    usb_host_hw_set_speed(addr, speed);
    usb_os_unlock(key);
}

/* 前の要求が、期待した長さまで成功した */
static bool got(size_t len)
{
    return s_enum.t.result == USB_OK && s_enum.t.len >= len;
}

bool usb_host_enumerate(uint8_t hub_port, usb_speed_t speed)
{
    co_t *co = &s_enum.co;
    usb_transfer_t *t = &s_enum.t;

    CO_BEGIN(co);
    s_enum.result = USB_ENUM_FAILED;
    s_enum.addr = 0;

    /* 1. 番号0のまま先頭の8バイトだけを読み、EP0の大きさを知る */
    s_device[0].ep0_size = 8;
    set_speed(0, speed);
    USB_HOST_REQUEST(co, t, 0, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0, 8, s_config);
    if (!got(8) || s_config[7] < 8 || s_config[7] > 64) {
        CO_RETURN(co);
    }

    /* 2. 番号を割り当てる */
    s_enum.is_hub = s_config[4] == 0x09;
    s_enum.addr = free_address(s_enum.is_hub, hub_port);
    if (s_enum.addr == 0) {
        s_enum.result = USB_ENUM_FULL;
        CO_RETURN(co);
    }
    s_device[0].ep0_size = s_config[7];
    USB_HOST_REQUEST(co, t, 0, 0, USB_REQ_SET_ADDRESS, s_enum.addr, 0, 0, NULL);
    if (!got(0)) {
        CO_RETURN(co);
    }
    s_device[s_enum.addr] = (device_t){ .used = true, .hub_port = hub_port, .ep0_size = s_device[0].ep0_size };
    set_speed(s_enum.addr, speed);
    s_enum.start_ms = s_now;
    CO_WAIT(co, s_now - s_enum.start_ms >= RECOVERY_MS);

    /* 3. 自己紹介 (記述子) を読む */
    USB_HOST_REQUEST(co, t, s_enum.addr, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0, 18, s_config);
    if (!got(18)) {
        goto failed;
    }
    device_found(s_enum.addr, s_config);
    USB_HOST_REQUEST(co, t, s_enum.addr, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_CONFIGURATION << 8, 0, 9, s_config);
    if (!got(9)) {
        goto failed;
    }
    s_enum.length = (uint16_t)(s_config[2] | s_config[3] << 8);
    if (s_enum.length > sizeof(s_config)) {
        usb_host_app->on_unusable(USB_UNUSABLE_KIND);         /* 読みきれないほど機能が多い */
        s_enum.result = USB_ENUM_OK;
        CO_RETURN(co);
    }
    USB_HOST_REQUEST(co, t, s_enum.addr, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_CONFIGURATION << 8, 0,
                     s_enum.length, s_config);
    if (!got(9)) {
        goto failed;
    }
    s_enum.length = (uint16_t)t->len;

    /* 4. 構成を選ぶと、機器が使えるようになる */
    USB_HOST_REQUEST(co, t, s_enum.addr, 0, USB_REQ_SET_CONFIGURATION, s_config[5], 0, 0, NULL);
    if (!got(0)) {
        goto failed;
    }
    open_classes(s_enum.addr, s_enum.length);
    s_enum.result = USB_ENUM_OK;
    CO_RETURN(co);

failed:
    usb_host_remove(s_enum.addr);
    CO_END(co);
}

/* ---- コネクタ (USB0_1) ---- */

static struct {
    co_t     co;
    uint32_t start_ms;
    unsigned tries;
    usb_speed_t speed;
} s_root;

static void root_reset(bool on)
{
    uint32_t key = usb_os_lock();

    usb_host_hw_reset(on);
    usb_os_unlock(key);
    s_root.start_ms = s_now;
}

static void low_speed(bool use)
{
    uint32_t key = usb_os_lock();

    usb_host_hw_low_speed(use);
    usb_os_unlock(key);
}

/* つながった機器を認識し、ハブなら、その先を見張り続ける。抜けると、usb_host_pollが最初に戻す */
static bool root_run(void)
{
    co_t *co = &s_root.co;

    CO_BEGIN(co);
    CO_WAIT(co, s_attached);
    s_root.start_ms = s_now;
    CO_WAIT(co, s_now - s_root.start_ms >= DEBOUNCE_MS);

    for (s_root.tries = 0; s_root.tries < TRIES; s_root.tries++) {
        root_reset(true);
        CO_WAIT(co, s_now - s_root.start_ms >= RESET_MS);
        s_root.speed = usb_host_hw_speed();
        root_reset(false);
        CO_WAIT(co, s_now - s_root.start_ms >= RECOVERY_MS);
        s_root.speed = usb_host_hw_speed();
        if (s_root.speed == USB_SPEED_NONE) {
            continue;
        }
        low_speed(s_root.speed == USB_SPEED_LOW);
        CO_WAIT(co, usb_host_enumerate(0, s_root.speed));
        if (s_enum.result == USB_ENUM_OK) {
            break;
        }
    }
    if (s_root.tries == TRIES) {
        usb_host_app->on_unusable(USB_UNUSABLE_SILENT);
    } else if (s_device[USB_HOST_HUB_ADDRESS].used) {
        low_speed(true);                /* ハブの先に低速の機器があると、この設定がなければバスが止まることがある */
        CO_WAIT(co, usb_host_hub_run());
    }
    CO_WAIT(co, !s_attached);
    CO_END(co);
}

/* 抜けた。ハブなら、その先の機器もすべて外れる */
static void detach_all(void)
{
    s_detached = false;
    s_root.co.line = 0;
    s_enum.co.line = 0;
    for (uint8_t i = 1; i <= USB_HOST_HUB_ADDRESS; i++) {
        usb_host_remove(i);
    }
}

/* ---- アプリから呼ぶ ---- */

bool usb_host_init(const usb_host_app_t *app)
{
    usb_host_app = app;
    usb_os_init();
    return usb_host_hw_init();
}

void usb_host_poll(uint32_t now_ms)
{
    s_now = now_ms;
    uint32_t key = usb_os_lock();
    if (usb_host_hw_stopped()) {
        usb_host_hw_detach();           /* 機器の状態も分からないので、抜けたことにする */
        s_stopped = true;
    }
    usb_os_unlock(key);

    if (s_detached) {
        detach_all();
    }
    request_poll();
    (void)root_run();
    for (uint8_t addr = 1; addr <= USB_HOST_DEVICE_MAX; addr++) {
        for (unsigned i = 0; i < CLASS_COUNT; i++) {
            if (s_device[addr].used) {
                s_classes[i]->poll(addr);
            }
        }
    }
}

void usb_host_power(bool on)
{
    usb_host_hw_vbus(on);
}

bool usb_host_overcurrent(void)
{
    return usb_host_hw_overcurrent();
}

bool usb_host_bus_stopped(void)
{
    if (!s_stopped) {
        return false;
    }
    s_stopped = false;
    return true;
}
