#ifndef FAT_H
#define FAT_H

#include <stdbool.h>
#include <stdint.h>

#define FAT_SECTOR_SIZE 512

typedef enum {
    FAT_OK,
    FAT_READ_ERROR,
    FAT_NOT_FAT,        /* exFAT、NTFS、フォーマットされていないものなど */
} fat_result_t;

typedef bool (*fat_read_t)(uint32_t sector, uint8_t buf[FAT_SECTOR_SIZE]);
/* 1項目につき1回呼ばれる。nameはUTF-8。falseを返すと、そこで終わる */
typedef bool (*fat_entry_t)(const char *name, uint32_t size, bool is_folder);

/* ルートにあるファイルとフォルダを順に知らせる。読むだけで、書き込みはしない */
fat_result_t fat_list_root(fat_read_t read, fat_entry_t entry);

#endif
