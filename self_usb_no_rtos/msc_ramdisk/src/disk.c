/* RAMディスク。拡張RAM (0x00800000から384KB) を、FAT12で初期化したディスクに見せる
 *
 * ブロック  内容
 *   0       ブートセクタ (ディスクの大きさや配置)
 *   1-3     FAT (ファイルの続きがどのクラスタにあるかの表)
 *   4-7     ルートディレクトリ (ファイル名、大きさ、先頭のクラスタ)
 *   8-767   ファイルの中身。1クラスタ = 1ブロックで、番号は2から始まる
 */
#include <string.h>
#include "app_config.h"
#include "disk.h"

#define FAT_BLOCKS      3UL
#define ROOT_BLOCKS     4UL
#define ROOT_ENTRIES    (ROOT_BLOCKS * DISK_BLOCK_SIZE / 32UL)
#define FAT_START       1UL
#define ROOT_START      (FAT_START + FAT_BLOCKS)
#define DATA_START      (ROOT_START + ROOT_BLOCKS)
#define CLUSTERS        (DISK_BLOCK_COUNT - DATA_START)

_Static_assert((CLUSTERS + 2UL) * 3UL / 2UL <= FAT_BLOCKS * DISK_BLOCK_SIZE, "FAT_BLOCKS is too small");
_Static_assert(CLUSTERS < 4085UL, "too many clusters for FAT12");

#define DATE    ((2026U - 1980U) << 9 | 1U << 5 | 1U)   /* 2026-01-01。時計がないため固定 */

static const char s_readme[] =
    "RX65N RAM disk\r\n"
    "\r\n"
    "Files are stored in the RAM of the RX65N.\r\n"
    "They are LOST when the board is reset or turned off.\r\n";

static uint8_t s_disk[DISK_BLOCK_COUNT][DISK_BLOCK_SIZE] __attribute__((section(".ram2"), aligned(4)));

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void format_boot_sector(uint8_t *p)
{
    memcpy(p, "\xEB\x3C\x90" "MSDOS5.0", 11);
    put16(p + 11, DISK_BLOCK_SIZE);
    p[13] = 1;                              /* 1クラスタのブロック数 */
    put16(p + 14, FAT_START);               /* FATより前のブロック数 */
    p[16] = 1;                              /* FATの数 */
    put16(p + 17, ROOT_ENTRIES);
    put16(p + 19, DISK_BLOCK_COUNT);
    p[21] = 0xF8;                           /* 固定ディスク型の媒体 */
    put16(p + 22, FAT_BLOCKS);
    put16(p + 24, 1);                       /* 1トラックのブロック数。今のPCは使わない */
    put16(p + 26, 1);                       /* ヘッド数。同上 */
    p[36] = 0x80;                           /* ドライブ番号 */
    p[38] = 0x29;                           /* 以下の3項目が有効 */
    put16(p + 39, USB_PRODUCT_ID);          /* 通し番号 (4バイト) */
    put16(p + 41, 0xCAFE);
    memcpy(p + 43, "RX65N DISK ", 11);
    memcpy(p + 54, "FAT12   ", 8);
    p[510] = 0x55;
    p[511] = 0xAA;
}

static void format_dir_entry(uint8_t *p, const char *name, uint8_t attr, uint32_t cluster, uint32_t size)
{
    memcpy(p, name, 11);                    /* 名前8文字と拡張子3文字。余りは空白 */
    p[11] = attr;
    put16(p + 16, DATE);                    /* 作成日 */
    put16(p + 18, DATE);                    /* 最後に読んだ日 */
    put16(p + 24, DATE);                    /* 更新日 */
    put16(p + 26, cluster);
    put16(p + 28, size);
    put16(p + 30, size >> 16);
}

void disk_format(void)
{
    uint8_t *root = s_disk[ROOT_START];

    memset(s_disk, 0, sizeof(s_disk));      /* 拡張RAMは起動時に初期化されない */
    format_boot_sector(s_disk[0]);

    /* FATは1項目12ビット。0番と1番は予約、2番 (README.TXT) は「ここで終わり」を表す0xFFF */
    memcpy(s_disk[FAT_START], "\xF8\xFF\xFF\xFF\x0F", 5);

    format_dir_entry(root, "RX65N DISK ", 0x08, 0, 0);          /* ディスクの名前 */
    format_dir_entry(root + 32, "README  TXT", 0x20, 2, sizeof(s_readme) - 1);
    _Static_assert(sizeof(s_readme) - 1 <= DISK_BLOCK_SIZE, "README.TXT must fit in one cluster");
    memcpy(s_disk[DATA_START], s_readme, sizeof(s_readme) - 1);
}

static uint8_t *disk_at(uint32_t block, uint32_t offset, uint32_t size)
{
    if (block >= DISK_BLOCK_COUNT || offset > sizeof(s_disk) - block * DISK_BLOCK_SIZE ||
        size > sizeof(s_disk) - block * DISK_BLOCK_SIZE - offset) {
        return NULL;
    }
    return &s_disk[block][0] + offset;
}

bool disk_read(uint32_t block, uint32_t offset, void *buf, uint32_t size)
{
    const uint8_t *p = disk_at(block, offset, size);

    if (p == NULL) {
        return false;
    }
    memcpy(buf, p, size);
    return true;
}

bool disk_write(uint32_t block, uint32_t offset, const void *buf, uint32_t size)
{
    uint8_t *p = disk_at(block, offset, size);

    if (p == NULL) {
        return false;
    }
    memcpy(p, buf, size);
    return true;
}
