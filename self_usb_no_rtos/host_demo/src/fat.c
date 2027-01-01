/* FAT12 / FAT16 / FAT32の、ルートにあるファイルの一覧を読む */
#include <stddef.h>
#include <string.h>
#include "fat.h"

#define LFN_PARTS       20      /* 長い名前は、13文字ずつ最大20個に分かれている */
#define LFN_CHARS       13
#define NAME_BYTES      (LFN_PARTS * LFN_CHARS * 3 + 1)

typedef struct {
    fat_read_t read;
    uint32_t fat_start;
    uint32_t data_start;        /* クラスタ2の場所 */
    uint32_t clusters;
    uint32_t sectors_per_cluster;
    uint32_t root_start;        /* FAT12/16: セクタ番号、FAT32: クラスタ番号 */
    uint32_t root_sectors;      /* FAT12/16だけ */
    bool fat32;
} volume_t;

typedef struct {
    uint16_t text[LFN_PARTS * LFN_CHARS];
    unsigned next;              /* 次に来るはずの番号。0なら全部そろった */
    uint8_t sum;
    bool valid;
} lfn_t;

static uint8_t s_sector[FAT_SECTOR_SIZE];
static uint8_t s_fat[FAT_SECTOR_SIZE];
static char s_name[NAME_BYTES];
static lfn_t s_lfn;

static uint32_t get16(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8;
}

static uint32_t get32(const uint8_t *p)
{
    return get16(p) | get16(p + 2) << 16;
}

/* FATのブートセクタなら、配置を求める */
static bool parse_boot_sector(volume_t *v, const uint8_t *p, uint32_t start)
{
    uint32_t spc = p[13], reserved = get16(p + 14), fats = p[16], entries = get16(p + 17);
    uint32_t total = get16(p + 19) ? get16(p + 19) : get32(p + 32);
    uint32_t fat_size = get16(p + 22) ? get16(p + 22) : get32(p + 36);
    uint32_t root_sectors = (entries * 32 + FAT_SECTOR_SIZE - 1) / FAT_SECTOR_SIZE;
    uint64_t used = reserved + (uint64_t)fats * fat_size + root_sectors;

    if (get16(p + 510) != 0xAA55 || (p[0] != 0xEB && p[0] != 0xE9) || get16(p + 11) != FAT_SECTOR_SIZE ||
        spc == 0 || (spc & (spc - 1)) != 0 || reserved == 0 || fats == 0 || fats > 2 || fat_size == 0 || used >= total) {
        return false;
    }
    v->fat_start = start + reserved;
    v->data_start = start + (uint32_t)used;
    v->sectors_per_cluster = spc;
    v->clusters = (total - (uint32_t)used) / spc;
    v->fat32 = get16(p + 22) == 0;
    v->root_start = v->fat32 ? get32(p + 44) : v->data_start - root_sectors;
    v->root_sectors = root_sectors;
    return true;
}

/* ディスクの先頭にFATがあるものと、区画 (パーティション) に分かれているものがある */
static fat_result_t find_volume(volume_t *v)
{
    uint32_t start[4];
    unsigned count = 0;

    if (!v->read(0, s_sector)) {
        return FAT_READ_ERROR;
    }
    if (parse_boot_sector(v, s_sector, 0)) {
        return FAT_OK;
    }
    if (get16(s_sector + 510) != 0xAA55) {
        return FAT_NOT_FAT;
    }
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *p = s_sector + 446 + i * 16;

        if (p[4] != 0 && get32(p + 8) != 0) {
            start[count++] = get32(p + 8);
        }
    }
    for (unsigned i = 0; i < count; i++) {
        if (!v->read(start[i], s_sector)) {
            return FAT_READ_ERROR;
        }
        if (parse_boot_sector(v, s_sector, start[i])) {
            return FAT_OK;
        }
    }
    return FAT_NOT_FAT;
}

static char *put_utf8(char *out, uint32_t c)
{
    if (c < 0x80) {
        *out++ = (char)((c < 0x20 || c == 0x7F) ? '?' : c);     /* 画面を乱す制御文字は出さない */
    } else if (c < 0x800) {
        *out++ = (char)(0xC0 | c >> 6);
        *out++ = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        *out++ = (char)(0xE0 | c >> 12);
        *out++ = (char)(0x80 | (c >> 6 & 0x3F));
        *out++ = (char)(0x80 | (c & 0x3F));
    } else {
        *out++ = (char)(0xF0 | c >> 18);
        *out++ = (char)(0x80 | (c >> 12 & 0x3F));
        *out++ = (char)(0x80 | (c >> 6 & 0x3F));
        *out++ = (char)(0x80 | (c & 0x3F));
    }
    return out;
}

/* 長い名前の一部。後ろの部分から順に並んでいる */
static void lfn_add(const uint8_t *p)
{
    static const uint8_t offset[LFN_CHARS] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    unsigned number = p[0] & 0x1F;

    if (p[0] & 0x40) {                          /* 最後の部分 = 最初に現れる */
        memset(s_lfn.text, 0, sizeof(s_lfn.text));
        s_lfn.valid = number >= 1 && number <= LFN_PARTS;
        s_lfn.sum = p[13];
    } else if (number == 0 || number != s_lfn.next || p[13] != s_lfn.sum) {
        s_lfn.valid = false;
    }
    if (!s_lfn.valid) {
        return;
    }
    for (unsigned i = 0; i < LFN_CHARS; i++) {
        s_lfn.text[(number - 1) * LFN_CHARS + i] = (uint16_t)get16(p + offset[i]);
    }
    s_lfn.next = number - 1;
}

/* 長い名前があればそれを、なければ8文字 + 3文字の短い名前を使う */
static void make_name(const uint8_t *p)
{
    char *out = s_name;
    uint8_t sum = 0;

    for (unsigned i = 0; i < 11; i++) {
        sum = (uint8_t)((sum << 7 | sum >> 1) + p[i]);
    }
    if (s_lfn.valid && s_lfn.next == 0 && s_lfn.sum == sum) {
        for (unsigned i = 0; i < LFN_PARTS * LFN_CHARS && s_lfn.text[i] != 0; i++) {
            uint32_t c = s_lfn.text[i];

            if (c >= 0xD800 && c < 0xDC00 && i + 1 < LFN_PARTS * LFN_CHARS && (s_lfn.text[i + 1] & 0xFC00) == 0xDC00) {
                c = 0x10000 + ((c & 0x3FF) << 10 | (s_lfn.text[++i] & 0x3FF));
            } else if (c >= 0xD800 && c < 0xE000) {
                c = '?';                        /* 組になっていないサロゲート */
            }
            out = put_utf8(out, c);
        }
    } else {
        for (unsigned i = 0; i < 11; i++) {
            if (p[i] == ' ') {
                continue;
            }
            if (i >= 8 && (i == 8 || out[-1] != '.') && memchr(s_name, '.', (size_t)(out - s_name)) == NULL) {
                *out++ = '.';
            }
            out = put_utf8(out, p[i] < 0x80 ? p[i] : '?');      /* 文字コードがPCの設定で変わるため表示しない */
        }
    }
    *out = '\0';
}

/* 1セクタ分の項目を調べる。続きがなければfalse */
static bool list_sector(const uint8_t *p, fat_entry_t entry)
{
    for (unsigned i = 0; i < FAT_SECTOR_SIZE; i += 32, p += 32) {
        if (p[0] == 0) {
            return false;                       /* ここから先は未使用 */
        }
        if (p[0] == 0xE5) {
            s_lfn.valid = false;                /* 削除済み */
        } else if ((p[11] & 0x3F) == 0x0F) {
            lfn_add(p);
        } else {
            if ((p[11] & 0x08) == 0) {          /* 0x08はディスクの名前 */
                make_name(p);
                if (!entry(s_name, get32(p + 28), (p[11] & 0x10) != 0)) {
                    return false;
                }
            }
            s_lfn.valid = false;
        }
    }
    return true;
}

fat_result_t fat_list_root(fat_read_t read, fat_entry_t entry)
{
    volume_t v = { .read = read };
    fat_result_t result = find_volume(&v);
    uint32_t cluster = v.root_start;

    if (result != FAT_OK) {
        return result;
    }
    s_lfn.valid = false;

    if (!v.fat32) {
        for (uint32_t i = 0; i < v.root_sectors; i++) {
            if (!read(v.root_start + i, s_sector)) {
                return FAT_READ_ERROR;
            }
            if (!list_sector(s_sector, entry)) {
                break;
            }
        }
        return FAT_OK;
    }

    /* FAT32のルートは、FATをたどって続きを探す。壊れて輪になっていても終わるよう、回数を限る */
    for (uint32_t n = 0; n < v.clusters && cluster >= 2 && cluster - 2 < v.clusters; n++) {
        for (uint32_t i = 0; i < v.sectors_per_cluster; i++) {
            if (!read(v.data_start + (cluster - 2) * v.sectors_per_cluster + i, s_sector)) {
                return FAT_READ_ERROR;
            }
            if (!list_sector(s_sector, entry)) {
                return FAT_OK;
            }
        }
        if (!read(v.fat_start + cluster / 128, s_fat)) {
            return FAT_READ_ERROR;
        }
        cluster = get32(s_fat + cluster % 128 * 4) & 0x0FFFFFFF;
    }
    return FAT_OK;
}
