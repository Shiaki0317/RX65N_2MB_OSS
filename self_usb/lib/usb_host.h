/* USBホストに共通の処理 (機器の認識、ハブ、機器の一覧)。割り込みの中では何もせず、すべてusb_host_pollで進める */
#ifndef USB_HOST_H
#define USB_HOST_H

#include "usb_co.h"
#include "usb_hid.h"
#include "usb_host_hw.h"

#define USB_HOST_DEVICE_MAX     2u      /* 同時に使える機器。ハブは数えない。アドレスは1から */
#define USB_HOST_HUB_ADDRESS    (USB_HOST_DEVICE_MAX + 1u)
#define USB_HOST_CONFIG_MAX     1024u   /* 読める構成記述子の長さ。機能の多い機器ほど長い */
#define USB_HOST_TIMEOUT_MS     1000u   /* 要求に答えない機器を待つ時間 */

/* ---- アプリから使う ---- */

typedef enum {
    USB_UNUSABLE_KIND,      /* キーボードでもUSBメモリでもない */
    USB_UNUSABLE_SILENT,    /* 答えない */
    USB_UNUSABLE_FULL,      /* 台数を超えた */
} usb_unusable_t;

/* 出来事を知らせる関数。アプリが用意する。usb_host_pollの中から呼ばれるので、待たずに終わること */
typedef struct {
    void (*on_found)(uint8_t addr, uint16_t vid, uint16_t pid, bool is_hub);    /* 機器が名乗った */
    void (*on_unusable)(usb_unusable_t reason);                                 /* つながった機器を使えない */
    void (*on_removed)(uint8_t addr, uint16_t vid, uint16_t pid);               /* 外れた。on_foundの後だけ */
    void (*on_keyboard)(uint8_t addr);                                          /* キーボードとして使える */
    void (*on_keys)(uint8_t addr, const usb_hid_keyboard_t *keys);              /* 押しているキーが変わった */
    void (*on_memory)(uint8_t addr);                                            /* USBメモリとして使える */
    void (*on_memory_read)(uint8_t addr, bool ok);                              /* usb_host_msc_readが終わった */
} usb_host_app_t;

bool usb_host_init(const usb_host_app_t *app);  /* ジャンパがデバイス用の位置ならfalse。5Vはまだ出さない */
void usb_host_poll(uint32_t now_ms);            /* 何度でも呼ぶ。5msより空けないこと */

/* 次の3つは、usb_host_pollと別のタスクからも呼べる */
void usb_host_power(bool on);                   /* USB0_1の5V */
bool usb_host_overcurrent(void);                /* 電流が多すぎる */
bool usb_host_bus_stopped(void);                /* 通信の異常でバスが止まった。1回だけtrueになる。5Vを入れ直すこと */

/* ---- ライブラリの中で使う (usb_host_hub.c、usb_host_hid.c、usb_host_msc.c) ---- */

/* 機器の種類ごとの処理 */
typedef struct {
    bool (*open)(uint8_t addr, const uint8_t *config, size_t len);  /* 構成記述子に使える機能があればtrue */
    void (*poll)(uint8_t addr);
    void (*close)(uint8_t addr);
} usb_host_class_t;

extern const usb_host_class_t usb_host_hid_class;
extern const usb_host_class_t usb_host_msc_class;
extern const usb_host_app_t  *usb_host_app;

uint32_t usb_host_now(void);                    /* 今のusb_host_pollの時刻 */

/* 要求を1つ送る。ほかの要求の途中ならfalseを返すので、trueになるまで呼び直す。tは結果が出るまで残しておく */
bool     usb_host_request(usb_transfer_t *t, uint8_t addr, uint8_t type, uint8_t request, uint16_t value,
                          uint16_t index, uint16_t length, void *buf);
uint8_t  usb_host_open_endpoint(uint8_t addr, const uint8_t *desc);     /* パイプの番号。開けなければ0 */
void     usb_host_transfer(usb_transfer_t *t, uint8_t pipe, void *buf, size_t len);
void     usb_host_abort(uint8_t pipe);          /* 時間切れ。USB_ERRORで終わらせる */
void     usb_host_clear_toggle(uint8_t pipe);

/* 構成記述子から、指定した種類のインターフェースを探す。なければNULL */
const uint8_t *usb_host_find_interface(const uint8_t *config, size_t len, uint8_t class_code, uint8_t subclass,
                                       uint8_t protocol);
/* そのインターフェースの中から、種類と向きの合うエンドポイントを探す。なければNULL */
const uint8_t *usb_host_find_endpoint(const uint8_t *config, size_t len, const uint8_t *interface, uint8_t type,
                                      uint8_t direction);

/* リセットした直後の機器を認識する (コルーチン)。結果はusb_host_enumerate_result */
typedef enum { USB_ENUM_OK, USB_ENUM_FAILED, USB_ENUM_FULL } usb_enum_result_t;
bool     usb_host_enumerate(uint8_t hub_port, usb_speed_t speed);       /* hub_port: コネクタに直接なら0 */
usb_enum_result_t usb_host_enumerate_result(void);
uint8_t  usb_host_device_at(uint8_t hub_port);  /* そこにつながっている機器のアドレス。なければ0 */
void     usb_host_remove(uint8_t addr);

void     usb_host_hub_open(const uint8_t *config, size_t len);
bool     usb_host_hub_run(void);                /* ハブの先の機器を見張り、認識する (コルーチン)。終わらない */

/* コルーチンの中で、要求を送り、結果が出るまで待つ */
#define USB_HOST_REQUEST(co, t, ...) \
    do { \
        CO_WAIT(co, usb_host_request(t, __VA_ARGS__)); \
        CO_WAIT2(co, (t)->result != USB_BUSY); \
    } while (0)

#endif
