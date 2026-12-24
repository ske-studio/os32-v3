#include "../fail.h"
#include "boot_names.h"
#include "bootinfo.h"
#include "dev.h"
#include "ext2_priv.h"
#include "ext2_medium_contract.h"
#include "os32_kapi_shared.h"
#include "platform_device.h"
#include "kstring.h"
#include "kmalloc.h"
#include "memmap.h"
#include "vfs.h"
#include "vfs_stdin.h"
#include "fd_redirect.h"
#include "pc98pt.h"

#ifdef SPARSE_DISK
#define BASE 8192
static u8 disk[2][512];
static void transfer(int lba, int n, void *dst, const void *src);
#else
#define BASE 32
static u8 disk[SECTORS][512];
#endif
static u32 heap[KHEAP_SIZE / sizeof(u32)];
volatile u32 tick_count;

static void observe(int lba, int n, const u8 *src);

static int disk_read(Device *d, int lba, int n, void *dst)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    observe(lba, n, NULL);
#ifdef SPARSE_DISK
    transfer(lba, n, dst, NULL);
#else
    kmemcpy(dst, disk[lba], n * 512);
#endif
    return 0;
}

static int disk_write(Device *d, int lba, int n, const void *src)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    observe(lba, n, src);
#ifdef SPARSE_DISK
    transfer(lba, n, NULL, src);
#else
    kmemcpy(disk[lba], src, n * 512);
#endif
    return 0;
}

static int disk_ioctl(Device *dev, int cmd, void *arg)
{
    if (cmd == DEV_BLOCK_RANGE) {
        struct dev_range *r = arg;
        return r->lba < SECTORS && r->count <= SECTORS - r->lba;
    }
    if (cmd != DEV_BLOCK_GEOMETRY) return -1;
    ((struct platform_disk_geometry *)arg)->total_sectors = SECTORS;
    return 0;
}
int bootinfo_part_geom(int drv, u16 *heads, u16 *spt)
{
    *heads = BASE == 32 ? 4 : 128;
    *spt = BASE / *heads;
    return BOOTINFO_GEOM_BIOS;
}
u32 ext2_current_time(void) { return 12345; }
void kprintf(u8 attr, const char *fmt, ...) {}
#ifndef SPARSE_DISK
void console_printf(u8 attr, const char *fmt, ...) {}
#endif
int res_owner_get(void) { return 1; }
int input_getchar_kapi(void) { __builtin_trap(); }
int fd_is_redirected(int fd) { __builtin_trap(); }
int fd_redirect_read(int fd, void *buf, u32 size) { __builtin_trap(); }
int fd_redirect_write(int fd, const void *buf, u32 size) { __builtin_trap(); }
void console_write(const char *buf, u32 size, u8 color) { __builtin_trap(); }
VfsStdinRead *exec_stdin_state(void) { __builtin_trap(); }

static void setup_disk(void)
{
    static Device hd = {.name = "hd0", .ioctl = disk_ioctl, .blk_read = disk_read, .blk_write = disk_write};
    kmalloc_init(heap, sizeof(heap));
    disk[1][PC98PT_OFF_MID] = PC98PT_MID_BOOTABLE;
    disk[1][PC98PT_OFF_SID] = PC98PT_SID_OS32;
    le16_wr(disk[1] + PC98PT_OFF_SCYL, 1);
    le16_wr(disk[1] + PC98PT_OFF_ECYL, SECTORS / BASE - 1);
    pc98_boot_names_bind();
    dev_bind_raw_disk(0, &hd);
    dev_register(&hd);
    ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops);
    FAIL_IF(ext2_init() || ext2_format(0, SECTORS - BASE), "format");
}
