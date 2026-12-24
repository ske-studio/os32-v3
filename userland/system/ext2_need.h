#ifndef EXT2_NEED_H
#define EXT2_NEED_H
#include "sys/fs/ext2/ext2_layout.h"

/* 直接 12、単一間接 block / 4、二重間接 (block / 4) の 2 乗 */
static inline unsigned long ext2_file_blocks(unsigned long size, unsigned long block)
{
    unsigned long data = size / block + ((size % block) ? 1UL : 0UL);
    unsigned long meta = 0;
    unsigned long per = block / 4UL;

    if (data > 12UL) meta += 1UL;                        /* 単一間接 */
    if (data > 12UL + per) {
        unsigned long rest = data - 12UL - per;
        meta += 1UL + rest / per + ((rest % per) ? 1UL : 0UL);  /* 二重間接 */
    }
    return data + meta;
}

static inline unsigned long inst_file_blocks(unsigned long size)
{
    return ext2_file_blocks(size, EXT2L_BLOCK_SIZE);
}

#endif
