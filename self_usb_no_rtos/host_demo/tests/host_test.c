/* lib/usb_host*.cとsrc/fat.cを、PCの上で試す。回路と機器は、lib/test/fake_host.hの偽物が行う */
#include "fat.h"
#include "usb_host.h"
#include "usb_host_hid.h"
#include "usb_host_msc.h"
#include "fake_host.h"

/* ---- アプリの役。知らせを、文字にして順に残す ---- */

static char s_log[4000];
static uint8_t s_memory_addr;
static int s_read_result = -1;          /* -1=途中、0=失敗、1=成功 */
static int s_read_calls;

#define LOG(...) snprintf(s_log + strlen(s_log), sizeof(s_log) - strlen(s_log), __VA_ARGS__)

static void on_found(uint8_t addr, uint16_t vid, uint16_t pid, bool is_hub)
{
    (void)addr;
    CHECK(vid == 0xCAFE);
    LOG("found %x%s\n", pid, is_hub ? " hub" : "");
}
static void on_unusable(usb_unusable_t reason) { LOG("unusable %d\n", reason); }
static void on_removed(uint8_t addr, uint16_t vid, uint16_t pid) { (void)addr; (void)vid; LOG("removed %x\n", pid); }
static void on_keyboard(uint8_t addr) { (void)addr; LOG("keyboard\n"); }
static void on_keys(uint8_t addr, const usb_hid_keyboard_t *keys) { (void)addr; LOG("key %02x\n", keys->keys[0]); }
static void on_memory(uint8_t addr) { s_memory_addr = addr; LOG("memory\n"); }
static void on_memory_read(uint8_t addr, bool ok) { CHECK(addr == s_memory_addr); s_read_result = ok; s_read_calls++; }

static const usb_host_app_t s_app = { on_found, on_unusable, on_removed, on_keyboard, on_keys, on_memory, on_memory_read };

static uint32_t s_ms;

static void run(unsigned ms)
{
    while (ms--) {
        for (int i = 0; i < 4; i++) {
            fake_run();
            usb_host_poll(s_ms);
        }
        s_ms++;
    }
    CHECK(s_locked == 0);
}

/* 前に呼んでからの知らせが、wantと同じか */
static bool logged(const char *want)
{
    bool same = strcmp(s_log, want) == 0;

    if (!same) {
        printf("期待:\n%s実際:\n%s", want, s_log);
    }
    s_log[0] = '\0';
    return same;
}

static void press_key(int dev, uint8_t key)
{
    s_dev[dev].keys[s_dev[dev].key_count++][2] = key;
}

static bool read_block(uint32_t block, uint8_t buf[FAT_SECTOR_SIZE])
{
    s_read_result = -1;
    if (!usb_host_msc_read(s_memory_addr, block, buf)) {
        return false;
    }
    for (int i = 0; s_read_result < 0 && i < 30000; i++) {
        run(1);
    }
    return s_read_result == 1;
}

/* ---- 試験 ---- */

static int s_kbd, s_kbd2, s_mem, s_mem2, s_hub, s_other;

static void test_keyboard(void)
{
    run(50);
    CHECK(logged(""));
    plug_root(s_kbd);
    run(50);
    CHECK(logged(""));                                  /* 落ち着くまで待つ */
    run(500);
    CHECK(logged("found 11\nkeyboard\n") && s_low_speed);
    run(5000);
    CHECK(logged(""));                                  /* 何も押さなくても、時間切れにならない */
    press_key(s_kbd, 0x04);
    press_key(s_kbd, 0);
    run(10);
    CHECK(logged("key 04\nkey 00\n"));
    s_dev[s_kbd].halted_in = true;
    press_key(s_kbd, 0x05);
    run(50);
    CHECK(logged("key 05\n") && !s_dev[s_kbd].halted_in);
    unplug_root();
    run(10);
    CHECK(logged("removed 11\n"));
    for (int i = 0; i < 10; i++) {
        plug_root(s_kbd);
        run(500);
        unplug_root();
        run((unsigned)(i * 7));
    }
    s_log[0] = '\0';
}

/* 認識のどの段階で抜いても、次は正しく認識する */
static void test_unplug_anytime(void)
{
    for (unsigned ms = 0; ms < 400; ms++) {
        plug_root(ms % 2 ? s_mem : s_kbd);
        run(ms);
        unplug_root();
        run(ms % 3);
    }
    run(10);
    s_log[0] = '\0';
    plug_root(s_mem);
    run(500);
    CHECK(logged("found 21\nmemory\n"));
    unplug_root();
    run(10);
    CHECK(logged("removed 21\n"));
}

static void test_bad_devices(void)
{
    plug_root(s_other);
    run(500);
    CHECK(logged("found 41\nunusable 0\n"));
    unplug_root();
    run(10);
    CHECK(logged("removed 41\n"));

    s_dev[s_mem].huge = true;
    plug_root(s_mem);
    run(500);
    CHECK(logged("found 21\nunusable 0\n"));
    unplug_root();
    run(10);
    s_dev[s_mem].huge = false;
    CHECK(logged("removed 21\n"));

    s_dev[s_mem].silent = true;
    plug_root(s_mem);
    run(1000);
    CHECK(logged("unusable 1\n"));
    unplug_root();
    run(10);
    s_dev[s_mem].silent = false;
    CHECK(logged(""));

    s_dev[s_kbd].fail_requests = 1;                     /* 1回だけ答えなくても、やり直して認識する */
    plug_root(s_kbd);
    run(1000);
    CHECK(logged("found 11\nkeyboard\n"));
    unplug_root();
    run(10);
    CHECK(logged("removed 11\n"));
}

static void test_memory(void)
{
    uint8_t buf[512];
    uint32_t count, size;

    s_dev[s_mem].not_ready = 5;                         /* すぐには使えない機器 */
    plug_root(s_mem);
    run(1500);
    CHECK(logged("found 21\nmemory\n"));
    CHECK(usb_host_msc_size(s_memory_addr, &count, &size) && count == FAKE_BLOCKS && size == 512);
    for (uint32_t i = 0; i < FAKE_BLOCKS; i++) {
        CHECK(read_block(i, buf) && memcmp(buf, s_disk[i], 512) == 0);
    }

    /* 一時的な失敗は、やり直して成功する */
    int resets = s_dev[s_mem].resets;
    s_dev[s_mem].fail_reads = 1;
    CHECK(read_block(3, buf) && memcmp(buf, s_disk[3], 512) == 0);
    s_dev[s_mem].stall_reads = 2;
    CHECK(read_block(4, buf) && memcmp(buf, s_disk[4], 512) == 0);
    CHECK(s_dev[s_mem].resets == resets);
    s_dev[s_mem].bad_status = 1;                        /* 結果が壊れている */
    CHECK(read_block(5, buf) && memcmp(buf, s_disk[5], 512) == 0 && s_dev[s_mem].resets == resets + 1);
    s_dev[s_mem].hang_reads = 1;                        /* 答えが来ない */
    CHECK(read_block(6, buf) && memcmp(buf, s_disk[6], 512) == 0 && s_dev[s_mem].resets == resets + 2);
    s_dev[s_mem].fail_reads = 3;                        /* ずっと失敗する */
    CHECK(!read_block(7, buf) && s_dev[s_mem].fail_reads == 0);
    CHECK(read_block(8, buf) && memcmp(buf, s_disk[8], 512) == 0);

    /* 読み出しの途中で抜いても、結果は1回だけ届く */
    int calls = s_read_calls;
    s_dev[s_mem].hang_reads = 1;
    s_read_result = -1;
    CHECK(usb_host_msc_read(s_memory_addr, 1, buf) && !usb_host_msc_read(s_memory_addr, 2, buf));
    run(5);
    unplug_root();
    run(10);
    CHECK(s_read_calls == calls + 1 && s_read_result == 0 && !usb_host_msc_read(s_memory_addr, 1, buf));
    CHECK(logged("removed 21\n"));
}

static void test_hub(void)
{
    uint8_t buf[512];

    plug_hub(s_hub, 1, s_kbd);
    plug_hub(s_hub, 3, s_mem);
    plug_root(s_hub);
    run(2000);
    CHECK(logged("found 31 hub\nfound 11\nkeyboard\nfound 21\nmemory\n"));
    press_key(s_kbd, 0x06);
    CHECK(read_block(9, buf) && memcmp(buf, s_disk[9], 512) == 0);
    run(5);
    CHECK(logged("key 06\n"));

    /* 片方を抜いても、もう一方は使える */
    unplug_hub(s_hub, 1);
    run(100);
    CHECK(logged("removed 11\n") && read_block(10, buf));
    plug_hub(s_hub, 2, s_kbd);
    run(1000);
    CHECK(logged("found 11\nkeyboard\n"));

    /* 3台目は使えない。閉じておき、1台を抜いた後に挿し直すと使える */
    plug_hub(s_hub, 4, s_mem2);
    run(1000);
    CHECK(logged("unusable 2\n"));
    unplug_hub(s_hub, 2);
    unplug_hub(s_hub, 4);
    run(100);
    CHECK(logged("removed 11\n"));
    plug_hub(s_hub, 4, s_mem2);
    run(1000);
    CHECK(logged("found 22\nmemory\n"));                /* USBメモリ2台 */
    CHECK(read_block(11, buf) && memcmp(buf, s_disk[11], 512) == 0);

    /* つながった直後に、自分で一度切れる機器。1回だけ認識する */
    unplug_hub(s_hub, 4);
    run(100);
    plug_hub(s_hub, 4, s_mem2);
    run(5);
    unplug_hub(s_hub, 4);
    run(80);
    plug_hub(s_hub, 4, s_mem2);
    run(1000);
    CHECK(logged("removed 22\nfound 22\nmemory\n"));

    /* 答えない機器があっても、次の機器を認識する */
    unplug_hub(s_hub, 4);
    run(100);
    s_dev[s_mem2].silent = true;
    plug_hub(s_hub, 1, s_mem2);
    plug_hub(s_hub, 2, s_kbd);
    run(3000);
    CHECK(logged("removed 22\nunusable 1\nfound 11\nkeyboard\n"));
    s_dev[s_mem2].silent = false;
    unplug_hub(s_hub, 1);
    run(100);

    /* ハブごと抜くと、その先もすべて外れる */
    unplug_root();
    run(10);
    CHECK(logged("removed 11\nremoved 21\nremoved 31\n"));
    plug_root(s_hub);
    run(2000);
    CHECK(logged("found 31 hub\nfound 11\nkeyboard\nfound 21\nmemory\n"));

    /* バスが止まったら、1回だけ知らせる */
    CHECK(!usb_host_bus_stopped());
    s_stop = true;
    run(5);
    CHECK(usb_host_bus_stopped() && !usb_host_bus_stopped());
    s_log[0] = '\0';
    plug_root(s_hub);
    run(2000);
    CHECK(logged("found 31 hub\nfound 11\nkeyboard\nfound 21\nmemory\n"));
    unplug_root();
    run(10);
    unplug_hub(s_hub, 2);
    unplug_hub(s_hub, 3);

    /* 同じ種類の2台と、ハブの先のハブ */
    plug_hub(s_hub, 1, s_kbd);
    plug_hub(s_hub, 2, s_kbd2);
    s_log[0] = '\0';
    plug_root(s_hub);
    run(2000);
    press_key(s_kbd2, 0x07);
    run(5);
    press_key(s_kbd, 0x08);
    run(5);
    CHECK(logged("found 31 hub\nfound 11\nkeyboard\nfound 12\nkeyboard\nkey 07\nkey 08\n"));
    unplug_root();
    run(10);
    s_log[0] = '\0';
}

/* ハブの先で、でたらめに抜き差しする。最後に、つながっている機器がすべて使える */
static void test_random_hub(void)
{
    int devs[] = { s_kbd, s_mem }, where[] = { 1, 2 };

    srand(1);
    plug_root(s_hub);
    for (int i = 0; i < 2000; i++) {
        int k = rand() % 2;
        if (where[k] != 0) {
            unplug_hub(s_hub, where[k]);
            where[k] = 0;
        } else {
            int port = rand() % 4 + 1;
            if (s_dev[s_hub].ports[port] < 0) {
                plug_hub(s_hub, port, devs[k]);
                where[k] = port;
            }
        }
        run((unsigned)(rand() % 300));
    }
    for (int k = 0; k < 2; k++) {
        if (where[k] == 0) {
            int port = 1;
            while (s_dev[s_hub].ports[port] >= 0) {
                port++;
            }
            plug_hub(s_hub, port, devs[k]);
        }
    }
    run(3000);
    uint8_t buf[512];
    s_log[0] = '\0';
    press_key(s_kbd, 0x09);
    run(5);
    CHECK(logged("key 09\n") && read_block(12, buf) && memcmp(buf, s_disk[12], 512) == 0);
    unplug_root();
    run(10);
    s_log[0] = '\0';
}

static void test_key_char(void)
{
    static const struct { uint8_t key; char normal, shifted; } want[] = {
        { 0x04, 'a', 'A' }, { 0x1D, 'z', 'Z' }, { 0x1E, '1', '!' }, { 0x26, '9', '(' }, { 0x27, '0', ')' },
        { 0x28, '\r', '\r' }, { 0x2A, '\b', '\b' }, { 0x2C, ' ', ' ' }, { 0x2D, '-', '_' }, { 0x31, '\\', '|' },
        { 0x33, ';', ':' }, { 0x34, '\'', '"' }, { 0x35, '`', '~' }, { 0x38, '/', '?' }, { 0x39, 0, 0 },
        { 0x54, '/', '/' }, { 0x58, '\r', '\r' }, { 0x59, '1', '1' }, { 0x63, '.', '.' }, { 0x64, 0, 0 }, { 0, 0, 0 },
    };

    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
        CHECK(usb_host_key_char(want[i].key, false) == want[i].normal);
        CHECK(usb_host_key_char(want[i].key, true) == want[i].shifted);
    }
}

static char s_names[200];
static bool show_entry(const char *name, uint32_t size, bool is_folder)
{
    snprintf(s_names + strlen(s_names), sizeof(s_names) - strlen(s_names), "%s %u %d\n", name, (unsigned)size, is_folder);
    return true;
}

/* USBメモリの読み出しを通して、FATの一覧を読む */
static void test_fat(void)
{
    uint8_t *boot = s_disk[0], *root = s_disk[4];

    memset(s_disk, 0, sizeof(s_disk));
    plug_root(s_mem);
    run(1500);
    CHECK(fat_list_root(read_block, show_entry) == FAT_NOT_FAT);
    memcpy(boot, "\xEB\x3C\x90", 3);
    memcpy(boot + 11, (uint8_t[]){ 0, 2, 1, 1, 0, 1, 16, 0, FAKE_BLOCKS, 0, 0xF8, 3, 0 }, 13);
    boot[510] = 0x55;
    boot[511] = 0xAA;
    memcpy(root, "README  TXT\x20", 12);
    root[28] = 123;
    memcpy(root + 32, "FOLDER     \x10", 12);
    CHECK(fat_list_root(read_block, show_entry) == FAT_OK && strcmp(s_names, "README.TXT 123 0\nFOLDER 0 1\n") == 0);
    unplug_root();
    run(10);
    CHECK(fat_list_root(read_block, show_entry) == FAT_READ_ERROR);
}

int main(void)
{
    for (int i = 0; i < FAKE_BLOCKS; i++) {
        for (int k = 0; k < 512; k++) {
            s_disk[i][k] = (uint8_t)rand();
        }
    }
    s_kbd = add_device(DEV_KEYBOARD, 0x11);
    s_kbd2 = add_device(DEV_KEYBOARD, 0x12);
    s_mem = add_device(DEV_MEMORY, 0x21);
    s_mem2 = add_device(DEV_MEMORY, 0x22);
    s_hub = add_device(DEV_HUB, 0x31);
    s_other = add_device(DEV_OTHER, 0x41);
    CHECK(usb_host_init(&s_app));
    usb_host_power(true);
    CHECK(s_vbus);

    test_keyboard();
    test_unplug_anytime();
    test_bad_devices();
    test_memory();
    test_hub();
    test_random_hub();
    test_key_char();
    test_fat();
    return test_result();
}
