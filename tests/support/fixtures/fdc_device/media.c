#include "dev.h"
#include "fdc.h"
#include "platform_device.h"
#include "kstring.h"
#include "fat/fatfs/ff.h"
#include "fat/fatfs/diskio.h"
#include "fat/fatfs/diskio_os32.h"

static const struct fdc_geom geom[] = {
    {.cyls = 77, .heads = 2, .spt = 8, .bps = 1024},
    {.cyls = 80, .heads = 2, .spt = 18, .bps = 512}
};
static u8 tracks[FDC_TRACK_SLOTS][FDC_TRACK_MAX_BYTES];
static u8 sectors[FDC_SECTOR_SLOTS][FDC_SECTOR_SLOT_BYTES];
static u32 generation[2];
static int slots, singles, fills, writes, protected;
static int last_drv, last_cyl, last_head, last_sect;
volatile u32 tick_count;

const struct fdc_geom *fdc_get_geom(int drv) { return &geom[drv]; }
u32 fdc_media_gen(int drv) { return generation[drv]; }
u8 *fdc_track_slot(int i) { slots++; return tracks[i]; }
u8 *fdc_sector_slot(int i) { slots++; return sectors[i]; }
int platform_ide_drive_present(int drv) { __builtin_trap(); }
int platform_disk_geometry_get(int drv, struct platform_disk_geometry *out) { __builtin_trap(); }

static void record(int drv, int cyl, int head, int sect)
{
    last_drv = drv;
    last_cyl = cyl;
    last_head = head;
    last_sect = sect;
}

int fdc_read_sector(int drv, int cyl, int head, int sect, void *dst)
{
    record(drv, cyl, head, sect);
    singles++;
    kmemset(dst, drv * 64 + sect + generation[drv], geom[drv].bps);
    return 0;
}

int fdc_read_sector_geom(int drv, int cyl, int head, int sect, const struct fdc_geom *g, void *dst)
{
    return fdc_read_sector(drv, cyl, head, sect, dst);
}

int fdc_read_sectors(int drv, int cyl, int head, int sect, int n, const struct fdc_geom *g, void *dst)
{
    record(drv, cyl, head, sect);
    fills++;
    for (int i = 0; i < n; i++)
        kmemset((u8 *)dst + i * g->bps, drv * 64 + sect + i + generation[drv], g->bps);
    return 0;
}

int fdc_write_sector(int drv, int cyl, int head, int sect, const void *src)
{
    record(drv, cyl, head, sect);
    generation[drv]++;
    writes++;
    return protected ? FDC_RC_WRITE_PROTECTED : 0;
}

int probe(void)
{
    static Device occupied = {.name = "fd1"};
    static u8 data[2048];
    DWORD capacity;
    WORD bps;
    u32 gen;
    dev_init();
    if (disk_initialize(0) != STA_NOINIT || dev_register(&occupied) ||
        !fdc_register_devices() || dev_count() != 1 || dev_get(0) != &occupied) return 1;
    dev_unregister(&occupied);
    if (fdc_register_devices() || dev_count() != 2) return 1;
    Device *fd = dev_find("fd0");
    if (dev_blk_read_lba(fd, 1230, 2, data) || singles != 2 || slots || fills ||
        last_cyl != 76 || last_head != 1 || last_sect != 8) return 2;
    if (disk_initialize(0) || slots != FDC_TRACK_SLOTS + FDC_SECTOR_SLOTS ||
        disk_ioctl(0, GET_SECTOR_COUNT, &capacity) || capacity != 1232 ||
        disk_ioctl(0, GET_SECTOR_SIZE, &bps) || bps != 1024) return 3;
    for (int i = 0; i < 2; i++) {
        if (disk_read(0, data, 0, 2) || fills != 1 || singles != 2 ||
            data[0] != 1 || data[2047] != 2) return 4;
    }
    if (dev_blk_write_lba(fd, 0, 1, data) || dev_media_check(fd, &gen) || gen != 1 ||
        disk_read(0, data, 0, 1) || fills != 2 || data[0] != 2) return 5;
    protected = 1;
    if (dev_blk_write_lba(fd, 0, 1, data) != -4 || disk_write(0, data, 0, 1) != RES_WRPRT ||
        disk_status(0) != STA_PROTECT || disk_write(0, data, 0, 1) != RES_WRPRT || writes != 3) return 6;
    diskio_set_fdd_drive(1);
    if (disk_read(0, data, 0, 1) != RES_NOTRDY || disk_write(0, data, 0, 1) != RES_NOTRDY ||
        disk_initialize(0) || slots != FDC_TRACK_SLOTS + FDC_SECTOR_SLOTS ||
        disk_ioctl(0, GET_SECTOR_COUNT, &capacity) || capacity != 2880 ||
        disk_ioctl(0, GET_SECTOR_SIZE, &bps) || bps != 512) return 3;
    if (disk_read(0, data, 2879, 1) || last_drv != 1 || last_cyl != 79 ||
        last_head != 1 || last_sect != 18 || data[511] != 82) return 4;
    protected = 0;
    if (disk_write(0, data, 2879, 1) || writes != 4) return 6;
    return 0;
}
