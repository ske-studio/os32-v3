#ifndef EXT2_NEED_H
#define EXT2_NEED_H
#include "sys/fs/ext2/ext2_layout.h"

/* 1KiB ブロック: 直接 12、単一間接 256、二重間接 256 × 256 */
static inline unsigned long inst_file_blocks(unsigned long size)
{
    unsigned long data = size / EXT2L_BLOCK_SIZE + ((size % EXT2L_BLOCK_SIZE) ? 1UL : 0UL);
    unsigned long meta = 0;
    unsigned long per = EXT2L_BLOCK_SIZE / 4UL;          /* 256 */

    if (data > 12UL) meta += 1UL;                        /* 単一間接 */
    if (data > 12UL + per) {
        unsigned long rest = data - 12UL - per;
        meta += 1UL + rest / per + ((rest % per) ? 1UL : 0UL);  /* 二重間接 */
    }
    return data + meta;
}

#endif
