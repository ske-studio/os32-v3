#ifndef EXT2_NEED_H
#define EXT2_NEED_H
#include "sys/fs/ext2/ext2_layout.h"

/* 直接 12 の後は、単一・二重・三重間接の順に表を数える。 */
static inline unsigned long ext2_file_blocks(unsigned long size, unsigned long block)
{
    unsigned long data = size / block + ((size % block) ? 1UL : 0UL);
    unsigned long meta = 0;
    unsigned long per = block / 4UL;

    if (data > 12UL) meta += 1UL;                        /* 単一間接 */
    if (data > 12UL + per) {
        unsigned long rest = data - 12UL - per;
        unsigned long span = per * per;
        unsigned long single = rest > span ? span : rest;
        meta += 1UL + (single + per - 1UL) / per;       /* 二重間接 */
        if (rest > span) {
            rest -= span;
            /* 三重間接の根と、データを指すまでの 2 段の表 */
            meta += 1UL + (rest + span - 1UL) / span + (rest + per - 1UL) / per;
        }
    }
    return data + meta;
}

static inline unsigned long inst_file_blocks(unsigned long size)
{
    return ext2_file_blocks(size, EXT2L_BLOCK_SIZE);
}

#endif
