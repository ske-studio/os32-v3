#include "dev.h"
#include "fdc.h"
#include "pc98.h"
#include "platform_device.h"
#include "kstring.h"
#include "fat/fatfs/ff.h"
#include "fat/fatfs/diskio.h"
#include "fat/fatfs/diskio_os32.h"
#include "tests/support/fixtures/fail.h"
#ifdef FAT12_PROBE
#include "sys/fs/fat/fatfs_vfs.c"

__asm__(".data\n.globl image\nimage:\n.incbin \"fat.img\"\n.text");
void wall_time_date(ClockDate *date) { *date = (ClockDate){.year = 2026, .month = 1, .day = 1}; }
__asm__(".data\n.globl image144\nimage144:\n.incbin \"fat144.img\"\n.text");
extern u8 image144[];
void kprintf(u8 attr, const char *fmt, ...) {}
void *kzalloc(u32 size)
{
    static FatFsCtx ctx;
    FAIL_IF(size != sizeof(ctx), "mount context");
    kmemset(&ctx, 0, size);
    return &ctx;
}
void kfree(void *ptr) {}
int bootinfo_part_geom(int drive, u16 *heads, u16 *spt) { __builtin_trap(); }

#endif
extern u8 image[];

static int requests;
int __real_dev_blk_write_lba(Device *, u32, int, const void *);
int __wrap_dev_blk_write_lba(Device *dev, u32 lba, int count, const void *buf)
{
    requests++;
    return __real_dev_blk_write_lba(dev, lba, count, buf);
}

static u8 *medium;
static const struct fdc_geom *geometry;
static int port_writes, empty;
static u8 *address(int cyl, int head, int sect)
{
    return medium + ((cyl * geometry->heads + head) * geometry->spt + sect - 1) * geometry->bps;
}

static u8 tracks[FDC_TRACK_SLOTS][FDC_TRACK_MAX_BYTES];
static u8 sectors[FDC_SECTOR_SLOTS][FDC_SECTOR_SLOT_BYTES];
static u32 write_generation[FDC_DRIVE_COUNT];
static unsigned int mode_144[FDC_DRIVE_COUNT];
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
    (void)port;
    __builtin_trap();
}

void fdc_probe_out(unsigned int port, unsigned int value)
{
    if (port != FDC_IO_3MODE) __builtin_trap();
    port_writes++;
    unsigned int selected_drive = value >> FDC_3M_DRV_SHIFT;
    if (selected_drive >= FDC_DRIVE_COUNT) __builtin_trap();
    if (value & FDC_3M_APPLY)
        mode_144[selected_drive] = (value & FDC_3M_MODE_144) ? 1 : 0;
}

u8 *__wrap_fdc_track_slot(int i) { slots++; return tracks[i]; }
u8 *__wrap_fdc_sector_slot(int i) { slots++; return sectors[i]; }
int platform_ide_drive_present(int drv) { __builtin_trap(); }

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
    if (medium) {
        if (fdc_get_geom(drv) != geometry) {
            fdc_media_answered = !empty;
            return -1;
        }
        kmemcpy(dst, address(cyl, head, sect), geometry->bps);
        return 0;
    }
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
    if (medium) {
        if (g != geometry) return -1;
        kmemcpy(dst, address(cyl, head, sect), n * g->bps);
        return 0;
    }
    fills++;
    for (int i = 0; i < n; i++)
        kmemset((u8 *)dst + i * g->bps, drv * 64 + sect + i + __wrap_fdc_media_gen(drv), g->bps);
    return 0;
}

/* Exercise the real command and DMA length with a simulated controller. */
static u8 command[9], dma_buffer[FDC_DMA_BUF_SIZE];
static int byte_index, dma_bytes, fdc_irq_fired, fdc_dma_owned = 1;
static u8 s_last_seek_st0;
static int eot[3];
static u32 fdc_dma_phys(void) { return 0; }
static void fdc_bump_gen(int drv) { write_generation[drv]++; }
static int fdc_seek(int drv, int cyl, int head) { return 0; }
static int fdc_recover(int drv) { FAIL("unexpected recovery"); }
static void fdc_abort_transfer(void) { FAIL("unexpected abort"); }
static void dma_chan_mask(int channel, int *owner) {}
static void fdc_forget_cyl(int drv) {}
static void fdc_report_fail(const char *op, int drv, int cyl, int head, int sect,
                            const char *phase, int have, const u8 *res, u8 st0) {}
static int dma_setup(u32 phys, u16 bytes, int write)
{
    dma_bytes = bytes;
    byte_index = 0;
    return 0;
}

static int fdc_send_byte(u8 value)
{
    FAIL_IF(byte_index >= sizeof(command), "command length");
    command[byte_index++] = value;
    return 0;
}

static int fdc_wait_irq(u32 ticks)
{
    int drv = command[1] & 3;
    int first = command[4], last = command[6];
    const struct fdc_geom *g = fdc_get_geom(drv);
    FAIL_IF(byte_index != sizeof(command) || command[0] != (FDC_OPT_MF | FDC_CMD_WRITE_DATA) ||
            first < 1 || last > g->spt || dma_bytes != (last - first + 1) * g->bps, "write EOT or DMA");
    record(drv, command[2], command[3], first);
    if (writes < 3) eot[writes] = last;
    writes++;
    if (medium) kmemcpy(address(last_cyl, last_head, first), dma_buffer, dma_bytes);
    return 0;
}

static int fdc_read_results(u8 *results, int n)
{
    kmemset(results, 0, n);
    if (protected) {
        results[0] = FDC_ST0_IC_MASK;
        results[1] = FDC_ST1_NW;
    }
    return n;
}

#include "fdc_command.inc"
#include "fdc_sector_transfer.inc"

int __wrap_fdc_write_sectors(int drv, int cyl, int head, int sect, int count,
                             const struct fdc_geom *g, const void *src)
{
    return fdc_transfer_sector_geom(drv, cyl, head, sect, count, g, 0, src, 1);
}

static void cross_tracks(Device *fd)
{
    static u8 buf[3 * FDC_DMA_BUF_SIZE];
    int spt = fd->spt;
    writes = 0;
    FAIL_IF(dev_blk_write_lba(fd, spt - 2, spt + 5, buf) || writes != 3 ||
            eot[0] != spt || eot[1] != spt || eot[2] != 3 ||
            last_cyl != 1 || last_head != 0 || last_sect != 1, "track write commands");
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

    cross_tracks(fd);
#ifdef FAT12_PROBE
    static FatFsCtx fat = {.vol = "0:"};
    static u32 src[128 * 1024 / sizeof(u32)], dst[sizeof(src) / sizeof(u32)];
    for (u32 i = 0; i < sizeof(src) / sizeof(u32); i++) src[i] = i;
    medium = image;
    geometry = &fdc_geom_2hd;
    FAIL_IF(fdc_set_media(0, FDC_MEDIA_2HD_1232) || f_mount(&fat.fatfs, fat.vol, 1), "mount FAT12");
    cross_tracks(fd);
    requests = writes = 0;
    FAIL_IF(fatfs_vfs_write(&fat, "/DATA.BIN", src, sizeof(src)) != sizeof(src), "write FAT12");
    FAIL_IF(fatfs_vfs_read(&fat, "/DATA.BIN", dst, sizeof(dst)) != sizeof(dst) ||
            __builtin_memcmp(src, dst, sizeof(src)), "read back FAT12");
    /* LBAs 11..138 span 17 tracks. The FAT copies and root updates add 4 writes. */
    FAIL_IF(requests != 5 || writes != 21, "FAT12 write count");
    f_mount(0, fat.vol, 0);

    /* HDD boot. Only fd0 supports 1.44 MB. */
    fdc_boot_media(BOOT_DRIVE_HDD, 1);
    FAIL_IF(fdc_set_media(1, FDC_MEDIA_2HD_1232), "fd1 setup");
    medium = image144;
    geometry = &fdc_geom_144;
    port_writes = 0;
    FAIL_IF(fatfs_vfs_mount(VFS_MOUNT_DEV_ENCODE(VFS_DEV_FD, 1)) || port_writes,
            "unsupported drive touched 04BEh");
    int id = VFS_MOUNT_DEV_ENCODE(VFS_DEV_FD, 0);
    FatFsCtx *ctx = fatfs_vfs_mount(id);
    FAIL_IF(!ctx || ctx->fatfs.ssize != 512 || !mode_144[0], "mount 1.44MB");
    kmemset(dst, 0, sizeof(dst));
    FAIL_IF(fatfs_vfs_write(ctx, "/DATA.BIN", src, sizeof(src)) != sizeof(src),
            "write 1.44MB");
    fatfs_vfs_umount(ctx);
    ctx = fatfs_vfs_mount(id);
    FAIL_IF(!ctx || fatfs_vfs_read(ctx, "/DATA.BIN", dst, sizeof(dst)) != sizeof(dst) ||
            __builtin_memcmp(src, dst, sizeof(src)), "read back 1.44MB");
    fatfs_vfs_umount(ctx);

    medium = image;
    geometry = &fdc_geom_2hd;
    ctx = fatfs_vfs_mount(id);
    FAIL_IF(!ctx || ctx->fatfs.ssize != 1024 || mode_144[0], "remount 2HD");
    fatfs_vfs_umount(ctx);
    port_writes = 0;
    kmemset(image, 0, geometry->bps);
    FAIL_IF(fatfs_vfs_mount(id) || port_writes, "non-FAT media changed format");
    geometry = 0; /* Both formats fail. */
    port_writes = 0;
    FAIL_IF(fatfs_vfs_mount(id) || !port_writes || mode_144[0] || fd->sect_size != 1024,
            "restore 2HD after failure");

    empty = 1;
    port_writes = 0;
    FAIL_IF(fatfs_vfs_mount(id) || port_writes, "empty drive tried both formats");

    /* A successful 1.44 MB boot overrides a missing BIOS bit. */
    fdc_boot_media(BOOT_DRIVE_FDD_144, 0);
    fdc_media_answered = 1;
    FAIL_IF(!mode_144[0] || dev_block_ioctl(fd, DEV_BLOCK_TOGGLE_FD_MEDIA, 0) ||
            mode_144[0], "boot drive capability");
#endif
    return 0;
}
