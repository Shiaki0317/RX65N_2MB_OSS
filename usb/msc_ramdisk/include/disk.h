#ifndef DISK_H
#define DISK_H

#include <stdbool.h>
#include <stdint.h>

#define DISK_BLOCK_SIZE     512UL       /* PCが読み書きする最小単位 (セクタ) */
#define DISK_BLOCK_COUNT    768UL       /* 384KB。拡張RAMの全部を使う */

void disk_format(void);                 /* 空のディスクにREADME.TXTを1つ置いた状態にする */

/* 範囲の外ならfalse */
bool disk_read(uint32_t block, uint32_t offset, void *buf, uint32_t size);
bool disk_write(uint32_t block, uint32_t offset, const void *buf, uint32_t size);

#endif
