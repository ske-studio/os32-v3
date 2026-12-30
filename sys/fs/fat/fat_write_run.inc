/* 常駐 FAT と FatX がそれぞれの diskio で使う。 */
#include "fat_write_run.h"

static DRESULT write_sectors(BYTE drive, const BYTE *buf, LBA_t sector, UINT count);
static struct fat_write_run *active;

void fat_write_begin(struct fat_write_run *run)
{
    run->outer = active;
    active = run;
}

static DRESULT flush_write_run(void)
{
    struct fat_write_run *run = active;
    if (!run || !run->count) return RES_OK;
    UINT count = run->count;
    run->count = 0;  /* 失敗しても同じ範囲を送り直さない。 */
    return write_sectors(run->drive, run->buf, run->sector, count);
}

/* 成功した書きは f_close の CTRL_SYNC で出し切っている。残るのは途中で失敗した分だけ。 */
void fat_write_end(void)
{
    active = active->outer;
}

DRESULT disk_write(BYTE drive, const BYTE *buf, LBA_t sector, UINT count)
{
    struct fat_write_run *run = active;
    if (!run) return write_sectors(drive, buf, sector, count);

    /* FatFs の窓や端の半端は直ちに書く。利用者の範囲に全体が入る物だけを借りる。 */
    u32 offset = (u32)buf - (u32)run->base;
    int direct = drive == run->drive && offset < run->size &&
                 count <= (run->size - offset) / run->bps;
    if (direct && run->count && sector == run->sector + run->count &&
        buf == run->buf + run->count * run->bps) {
        run->count += count;
        return RES_OK;
    }
    DRESULT rc = flush_write_run();
    if (rc != RES_OK) return rc;
    if (!direct) return write_sectors(drive, buf, sector, count);
    run->buf = buf;
    run->sector = sector;
    run->count = count;
    return RES_OK;
}
