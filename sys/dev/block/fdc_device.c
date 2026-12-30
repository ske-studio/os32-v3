#include "fdc.h"
#include "fdc_track.h"
#include "dev.h"
#include "kstring.h"
#include "kprintf.h"

static struct fdc_track_cache fdd_track;
static int fdd_track_ready = 0;

/* 受け皿を fdc.c から借りる (最初の 1 回だけ)。 */
static void fdd_track_setup(void)
{
    int i;

    if (fdd_track_ready) return;
    for (i = 0; i < FDC_TRACK_SLOTS; i++) {
        fdc_track_init(&fdd_track, i, fdc_track_slot(i));
    }
    for (i = 0; i < FDC_SECTOR_SLOTS; i++) {
        fdc_track_init_sector(&fdd_track, i, fdc_sector_slot(i));
    }
    fdd_track_ready = 1;
}

/* 先読みとセクタキャッシュの数を 1 行で出す (起動時、sys/platform/pc98/kernel.c)。 */
void diskio_print_fdd_cache(const char *tag)
{
    if (fdd_track.sec_hits + fdd_track.trk_hits + fdd_track.fills == 0) return;
    kprintf(KLOG_ATTR, "[fdc] %s: cache sec_hit=%u trk_hit=%u fill=%u idle=%u\n",
            tag, (unsigned int)fdd_track.sec_hits,
            (unsigned int)fdd_track.trk_hits, (unsigned int)fdd_track.fills,
            (unsigned int)fdd_track.idle_drops);
}

static int fdd_ops_read_multi(void *ctx, int drv, int cyl, int head, int sect,
                              int count, const struct fdc_geom *g, void *buf)
{
    (void)ctx;
    return fdc_read_sectors(drv, cyl, head, sect, count, g, buf);
}

static int fdd_ops_read_one(void *ctx, int drv, int cyl, int head, int sect,
                            const struct fdc_geom *g, void *buf)
{
    (void)ctx;
    return fdc_read_sector_geom(drv, cyl, head, sect, g, buf);
}

static void fdd_ops_copy(void *dst, const void *src, u32 n)
{
    kmemcpy(dst, src, n);
}

static u32 fdd_ops_gen(void *ctx, int drv)
{
    (void)ctx;
    return fdc_media_gen(drv);
}

/* 2 秒規則の時計 (sys/dev/block/fdc_track.h の FDC_TRACK_IDLE_TICKS)。 */
extern volatile u32 tick_count;
static u32 fdd_ops_now(void *ctx)
{
    (void)ctx;
    return tick_count;
}

static const struct fdc_track_ops fdd_track_ops = {
    fdd_ops_read_multi, fdd_ops_read_one, fdd_ops_copy, fdd_ops_gen,
    fdd_ops_now, 0
};

static int fdd_ioctl(Device *dev, int cmd, void *arg)
{
    if (cmd == DEV_BLOCK_TOGGLE_FD_MEDIA) return fdc_toggle_media(dev->bus_id);
    if (cmd == DEV_BLOCK_RESET_READ_CACHE) {
        fdd_track_setup();
        fdc_track_invalidate(&fdd_track);
        return 0;
    }
    if (cmd == DEV_BLOCK_READ_AHEAD && arg && fdd_track_ready) {
        struct dev_read_ahead *req = arg;
        return fdc_track_read(&fdd_track, &fdd_track_ops, dev->bus_id,
                              fdc_get_geom(dev->bus_id), req->lba, req->count, req->dst);
    }
    return -1;
}

static int fdd_read(Device *dev, u16 cyl, u8 head, u8 sect, void *buf)
{
    return fdc_read_sector(dev->bus_id, cyl, head, sect, buf);
}

_Static_assert(FDC_RC_WRITE_PROTECTED == DEV_BLOCK_WRITE_PROTECTED, "write protection result");

static int fdd_write_lba(Device *dev, u32 lba, int count, const void *buf)
{
    const struct fdc_geom *g = fdc_get_geom(dev->bus_id);
    const u8 *src = buf;
    while (count > 0) {
        struct fdc_run run;
        int n = fdc_track_split(g, lba, count, &run);
        if (!n) return -1;
        int rc = fdc_write_sectors(dev->bus_id, run.cyl, run.head, run.sect, n, g, src);
        if (rc) return rc;
        lba += n;
        count -= n;
        src += n * g->bps;
    }
    return 0;
}

static int fdd_media_check(Device *dev, u32 *generation)
{
    *generation = fdc_media_gen(dev->bus_id);
    return 0;
}

static Device drives[] = {
    { .name = "fd0", .bus_id = 0 }, { .name = "fd1", .bus_id = 1 }
};

void fdc_update_device_geometry(int drv)
{
    Device *dev = &drives[drv];
    const struct fdc_geom *g = fdc_get_geom(drv);
    dev->sect_size = g->bps;
    dev->total_sects = (u32)g->cyls * g->heads * g->spt;
    dev->cyls = g->cyls;
    dev->heads = g->heads;
    dev->spt = g->spt;
}

int fdc_register_devices(void)
{
    for (int i = 0; i < 2; i++) {
        Device *dev = &drives[i];
        fdc_update_device_geometry(i);
        dev->type = DEV_BLOCK;
        dev->bus_type = DEV_BUS_FDC;
        dev->ioctl = fdd_ioctl;
        dev->blk_read_chs = fdd_read;
        dev->blk_write_u32 = fdd_write_lba;
        dev->media_check = fdd_media_check;
        if (dev_register(dev)) {
            if (i) dev_unregister(&drives[0]);
            return -1;
        }
    }
    return 0;
}
