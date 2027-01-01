/* USBメモリ (ホスト側)。読むだけで、書き込みはしない */
#ifndef USB_HOST_MSC_H
#define USB_HOST_MSC_H

#include "usb_host.h"

/* usb_host_pollと別のタスクからも呼べる。bufは、usb_host_app_tのon_memory_readが呼ばれるまで残しておく。
 * bufの大きさは、usb_host_msc_sizeのblock_size。受け付けたら必ず1回、on_memory_readで結果を知らせる
 * (途中で外れたときも)。受け付けられなければfalse */
bool usb_host_msc_read(uint8_t addr, uint32_t block, void *buf);    /* 1ブロック読む */
bool usb_host_msc_size(uint8_t addr, uint32_t *block_count, uint32_t *block_size);

#endif
