#ifndef FAT_WRITE_RUN_H
#define FAT_WRITE_RUN_H

#include "fatfs/ff.h"

/* ff_write_file の入力が有効な間だけ、直接転送を束ねる。 */
struct fat_write_run {
    struct fat_write_run *outer;  /* loop の裏も FatX の場合、外側の入力範囲に戻す。 */
    BYTE drive;
    const BYTE *base;
    UINT size, bps;
    const BYTE *buf;
    LBA_t sector;
    UINT count;
};

void fat_write_begin(struct fat_write_run *run);
void fat_write_end(void);

#endif
