/* Real formatter, PC-98 partition parser and loop driver run against files in
 * the fixture directory. Trace physical byte ranges including image headers. */
#include <stdio.h>
#include "../fail.h"
#include <stdlib.h>
#include <string.h>
#include "dev.h"
#include "platform_device.h"
#include "bootinfo.h"
#include "ext2.h"
#include "ext2_medium_contract.h"
#include "loop_contract.h"
#include "vfs.h"

static const char *state;
static FILE *backing;
static const char *opened;
static Device disks[4];
static u32 capacity;
static int recording;

static int mode(const char *value) { return strcmp(state, value) == 0; }
int vfs_part_busy(int unit, u32 start, u32 sectors)
{
    return mode("mounted") ? 0 : -1;
}
int vfs_dev_mount_count(int drv)
{
    if (drv >= OS32_DRV_LOOP(0) && drv < OS32_DRV_LOOP(4)) return 0;
    if (drv == OS32_DRV_USB(0)) return 1;
    if (drv == OS32_DRV_USB(1)) return 0;
    if (drv < 0 || drv > 3) abort();
    return mode("mounted");
}
void *kmalloc(u32 n) { return mode("no-memory") ? NULL : malloc(n); }
void kfree(void *p) { free(p); }
void kprintf(u8 attr, const char *fmt, ...) {}
void console_printf(u8 attr, const char *fmt, ...)
{
    if (strstr(fmt, "4096-byte blocks") || strstr(fmt, "not enough memory")) fputs(fmt, stdout);
}
void *kmemset(void *p, int c, u32 n) { return memset(p, c, n); }
void *kmemcpy(void *p, const void *q, u32 n) { return memcpy(p, q, n); }
u32 ext2_current_time(void) { return 12345; }
void ext2_read_cache_reset(void) { puts("cache"); }

Device *dev_raw_disk(unsigned unit)
{
    FAIL_IF(!state, "USB reached HD");
    printf("lookup %u\n", unit);
    return unit < 4 && !mode("absent") ? &disks[unit] : NULL;
}

static int disk_ioctl(Device *disk, int cmd, void *arg)
{
    if (cmd == DEV_BLOCK_MOUNTED || cmd == DEV_BLOCK_UNMOUNTED || cmd == DEV_BLOCK_FLUSH)
        return 0;
    if (cmd == DEV_BLOCK_BACKING_STALE) return mode("swapped") ? 2 : 0;
    if (cmd == DEV_BLOCK_GEOMETRY) {
        printf("geometry %d\n", disk->bus_id);
        ((struct platform_disk_geometry *)arg)->total_sectors = capacity;
        return mode("geometry-error") ? -1 : 0;
    }
    if (cmd == DEV_BLOCK_RANGE) {
        struct dev_range *r = arg;
        return r->lba < capacity && r->count <= capacity - r->lba;
    }
    return -1;
}
int bootinfo_part_geom(int drv, u16 *heads, u16 *spt)
{
    printf("partition-geometry %d\n", drv);
    *heads = 1;
    *spt = capacity > 1000000 ? 64 : 17;
    if (mode("no-bios")) return -1;
    return mode("identify") ? BOOTINFO_GEOM_IDENTIFY : BOOTINFO_GEOM_BIOS;
}
Device *dev_find(const char *name)
{
    printf("find %s\n", name);
    for (int i = 0; i < 4; i++)
        if (disks[i].name && !strcmp(name, disks[i].name)) return &disks[i];
    return NULL;
}

static int hd_io(Device *dev, int lba, int count, void *dst, const void *src)
{
    printf("%c %s %d %d\n", src ? 'W' : 'R', dev->name, lba, count);
    if ((src && (mode("write-error") || mode("swapped"))) || (!src && mode("read-error")) ||
        (!src && lba != 1 && mode("data-read-error"))) return -1;
    FILE *file = fopen(dev->name, "r+b");
    if (!file || fseek(file, (long)lba * 512, SEEK_SET)) abort();
    int done = src ? fwrite(src, 512, count, file) : fread(dst, 512, count, file);
    fclose(file);
    return done == count ? 0 : -1;
}
static int hd_read(Device *d, int l, int n, void *p) { return hd_io(d,l,n,p,NULL); }
static int hd_write(Device *d, int l, int n, const void *p) { return hd_io(d,l,n,NULL,p); }
int dev_blk_read_lba(Device *d, u32 l, int n, void *p) { return d->blk_read(d,l,n,p); }
int dev_blk_write_lba(Device *d, u32 l, int n, const void *p) { return d->blk_write(d,l,n,p); }
int dev_register(Device *dev) { return 0; }

int vfs_open(const char *path, int flags)
{
    flags &= ~KAPI_O_LARGEFILE;
    if (flags && mode("readonly")) return -1;
    backing = fopen(path, flags ? "r+b" : "rb");
    opened = path;
    return backing ? 1 : -1;
}
void vfs_close(int fd) { fclose(backing); }
int vfs_get_size64(int fd, u64 *out) { fseek(backing, 0, SEEK_END); *out = ftell(backing); return 0; }
int vfs_fd_backing_stale(int fd) { return 0; }
int vfs_fd_set_pinned(int fd, int on) { return 0; }
int vfs_fd_set_protect(int fd, int on) { return 0; }
int vfs_seek64(int fd, i64 off, int whence, u64 *out)
{
    if (fseek(backing, off, whence)) return -1;
    *out = ftell(backing);
    return 0;
}
int vfs_read_fd(int fd, void *buf, u32 n)
{
    if (recording) printf("R %s %ld %lu\n", opened, ftell(backing), n);
    return fread(buf, 1, n, backing);
}
int vfs_write_fd(int fd, const void *buf, u32 n)
{
    printf("W %s %ld %lu\n", opened, ftell(backing), n);
    return fwrite(buf, 1, n, backing);
}

static int ready(Device *d, u32 *gen) { *gen = 1; return 0; }

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "registration")) {
        if (ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_ide_ops) != -1 ||
            ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_loop_ops) ||
            ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_loop_ops) != -1 ||
            ext2_medium_register(EXT2_MEDIUM_HD, NULL) != -1 ||
            ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops) ||
            ext2_medium_register(EXT2_MEDIUM_USB + 1, &ext2_medium_loop_ops) != -1)
            return 1;
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "usb")) {
        const struct ext2_medium_ops *usb = &ext2_medium_usb_ops;
        FAIL_IF(ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops) ||
                ext2_format(0x700, 0) != EXT2_ERR_IO ||
                ext2_format_at(0x701, 0, 128) != EXT2_ERR_IO, "USB unregistered");
        FAIL_IF(ext2_medium_register(EXT2_MEDIUM_USB, usb) ||
                ext2_loop_medium(0x700) != usb || ext2_loop_medium(0x701) != usb ||
                ext2_loop_medium(0x702) || ext2_format(0x702, 0) != EXT2_ERR_IO, "usb_claims");
        for (int hd = 0; hd <= OS32_DRV_HDPART(3, 63); hd++)
            FAIL_IF(ext2_loop_medium(hd), "usb_claims");
        FAIL_IF(ext2_format(0x700, 0) != EXT2_ERR_BUSY, "format_mounted_ud_busy");
        u32 start, len;
        disks[0] = (Device){.name="ud1", .sect_size=2048, .media_check=ready};
        FAIL_IF(usb->find_part(0x701, &start, &len, NULL) != EXT2_ERR_INVAL, "usb_rejects_2048");
        state = "ok";
        disks[0] = (Device){.name="ud1", .sect_size=512, .media_check=ready,
                            .total_sects=513 * 2048 + 7, .ioctl=disk_ioctl,
                            .blk_read=hd_read, .blk_write=hd_write};
        FAIL_IF(ext2_format(OS32_DRV_USB(1), 0), "usb_large_format");
        state = "swapped";
        FAIL_IF(ext2_format(OS32_DRV_USB(1), 0) != OS32_ERR_STALE, "usb_swapped_reason");
        state = "write-error";
        FAIL_IF(ext2_format(OS32_DRV_USB(1), 0) != EXT2_ERR_IO, "usb_write_error");
        return 0;
    }
    int drv = atoi(argv[1]), providers = atoi(argv[2]), slot = drv - 0x600;
    state = argv[3];
    capacity = strtoul(argv[4], NULL, 10);
    const char *names[] = {"hd0","hd1","hd2","hd3"};
    for (int i = 0; i < 4; i++)
        disks[i] = (Device){.name=names[i], .bus_id=i, .ioctl=disk_ioctl, .blk_read=hd_read, .blk_write=hd_write};
    if (providers & 1)
        if (ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops)) abort();
    if (providers & 2)
        if (ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_loop_ops)) abort();
    if (strcmp(argv[7], "-")) {
        if (loop_dev_attach(argv[7], slot)) abort();
        if (mode("detach") || mode("reattach")) loop_dev_detach(slot);
        if (mode("reattach") && loop_dev_attach("new.nhd", slot)) abort();
    }
    recording = 1;
    int start = atoi(argv[5]), length = atoi(argv[6]);
    int rc = start < 0 ? ext2_format(drv, length) : ext2_format_at(drv, start, length);
    printf("result %d\n", rc);
    return 0;
}
