#include "dev.h"
#include "fdc.h"
#include "platform_device.h"
#include "kstring.h"
#include "fat/fatfs/ff.h"
#include "fat/fatfs/diskio.h"
#include "fat/fatfs/diskio_os32.h"

static u8 tracks[FDC_TRACK_SLOTS][FDC_TRACK_MAX_BYTES];
static u8 sectors[FDC_SECTOR_SLOTS][FDC_SECTOR_SLOT_BYTES];
static u32 write_generation[FDC_DRIVE_COUNT];
static unsigned int mode_144[FDC_DRIVE_COUNT], selected_drive;
static int slots, singles, fills, writes, protected;
static int last_drv, last_cyl, last_head, last_sect;
volatile u32 tick_count;

/* The real setter bumps the media generation. Account for simulated writes too. */
u32 __real_fdc_media_gen(int drv);
u32 __wrap_fdc_media_gen(int drv)
{
    return __real_fdc_media_gen(drv) + write_generation[drv];
}

unsigned int fdc_probe_in(unsigned int port)
{
    if (port != FDC_IO_3MODE) __builtin_trap();
    return mode_144[selected_drive];
}

void fdc_probe_out(unsigned int port, unsigned int value)
{
    if (port != FDC_IO_3MODE) __builtin_trap();
    selected_drive = value >> FDC_3M_DRV_SHIFT;
    if (selected_drive >= FDC_DRIVE_COUNT) __builtin_trap();
    if (value & FDC_3M_APPLY)
        mode_144[selected_drive] = (value & FDC_3M_MODE_144) ? FDC_3M_CUR_144 : 0;
}

u8 *__wrap_fdc_track_slot(int i) { slots++; return tracks[i]; }
u8 *__wrap_fdc_sector_slot(int i) { slots++; return sectors[i]; }
int platform_ide_drive_present(int drv) { __builtin_trap(); }
int platform_disk_geometry_get(int drv, struct platform_disk_geometry *out) { __builtin_trap(); }

static void record(int drv, int cyl, int head, int sect)
{
    last_drv = drv;
    last_cyl = cyl;
    last_head = head;
    last_sect = sect;
}

int __wrap_fdc_read_sector(int drv, int cyl, int head, int sect, void *dst)
{
    record(drv, cyl, head, sect);
    singles++;
    kmemset(dst, drv * 64 + sect + __wrap_fdc_media_gen(drv), fdc_get_geom(drv)->bps);
    return 0;
}

int __wrap_fdc_read_sector_geom(int drv, int cyl, int head, int sect, const struct fdc_geom *g, void *dst)
{
    return __wrap_fdc_read_sector(drv, cyl, head, sect, dst);
}

int __wrap_fdc_read_sectors(int drv, int cyl, int head, int sect, int n, const struct fdc_geom *g, void *dst)
{
    record(drv, cyl, head, sect);
    fills++;
    for (int i = 0; i < n; i++)
        kmemset((u8 *)dst + i * g->bps, drv * 64 + sect + i + __wrap_fdc_media_gen(drv), g->bps);
    return 0;
}

int __wrap_fdc_write_sector(int drv, int cyl, int head, int sect, const void *src)
{
    record(drv, cyl, head, sect);
    write_generation[drv]++;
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
    if (fdc_set_media(1, FDC_MEDIA_2HD_1440) || fdc_register_devices() || dev_count() != 2) return 1;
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
        last_head != 1 || last_sect != 18 || data[511] != 83) return 4;
    protected = 0;
    if (disk_write(0, data, 2879, 1) || writes != 4) return 6;

    diskio_set_fdd_drive(0);
    if (disk_initialize(0) || disk_read(0, data, 1231, 1) ||
        last_drv != 0 || last_cyl != 76 || last_head != 1 || last_sect != 8) return 4;
    int old_fills = fills;
    if (fdc_set_media(0, FDC_MEDIA_2HD_1440) || dev_find("fd0") != fd) return 7;

    /* Keep the same initialized FatFs drive across the geometry change. */
    data[512] = 0;
    if (disk_read(0, data, 2879, 1) || fills != old_fills + 1 ||
        last_drv != 0 || last_cyl != 79 || last_head != 1 || last_sect != 18 ||
        data[511] != 22 || data[512] != 0) return 8;
    if (disk_ioctl(0, GET_SECTOR_COUNT, &capacity) || capacity != 2880 ||
        disk_ioctl(0, GET_SECTOR_SIZE, &bps) || bps != 512) return 7;
    if (disk_write(0, data, 2879, 1) || writes != 5 ||
        last_drv != 0 || last_cyl != 79 || last_head != 1 || last_sect != 18) return 9;
    return 0;
}
