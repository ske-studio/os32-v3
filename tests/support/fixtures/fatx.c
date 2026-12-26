#include "fail.h"
#include "fat/fatx_module.h"
#include "fat/fatx_diskio.h"
#include "fat/fatfs/ff.h"
#include "dev.h"
#include "fat/fatfs/diskio.h"
#include "sys/kern/module/module_runtime.h"
#include "kstring.h"
#include "kprintf.h"
#include "kmalloc.h"
#include "loop_contract.h"
#include "wall_time.h"

static int ss, media_error, backing, expired, write_error, writes;
enum { FLAT_RW, FLAT_RO, D88 } image_type;
static u32 sectors, generation = 7;
static u32 heap[2048];
static Device device;
static struct fat_part part;
static int allowed, part_error, busy, loads, missing;
static int (*start)(struct module_record *, u32, u32 *);
const u32 fatx_kexports[1];
const struct module_symbol_contract fatx_import_contracts[1], fatx_export_contracts[1];

int platform_module_pair(u32 *out) { return 1; }
int module_load(const struct module_request *r, struct module_handle *h)
{
    ++loads;
    start = r->lifecycle.start;
    *h = (struct module_handle){0};
    return missing;
}
int module_start(struct module_handle h) { return start(0, (u32)fatx_module_init, 0); }
int vfs_part_busy(int unit, u32 base, u32 len) { return busy ? 0 : -1; }
Device *dev_raw_disk(unsigned unit) { return unit == 1 ? &device : 0; }
int platform_fat_part(int unit, unsigned n, int formatting, struct fat_part *out)
{
    if (unit != 1 || n != 2) return -3;
    *out = part;
    return part_error;
}
static int exec_disk_write_allowed(void) { return allowed; }
#define KAPI_HIT(slot) ((void)0)
#include "format_wrapper.inc"

void *kzalloc(u32 n)
{
    FAIL_IF(n > sizeof(heap), "context size");
    return kmemset(heap, 0, n);
}

void kfree(void *p) { FAIL_IF(p != heap, "context release"); }
void kprintf(u8 attr, const char *fmt, ...) {}
void wall_time_date(ClockDate *t) { *t = (ClockDate){.year=2026, .month=1, .day=1}; }
void vfs_fd_stale_mount(void *ctx) { expired++; }

/* i386 pread64 / pwrite64 on the inherited sparse file. */
static int transfer(int writing, u32 lba, int count, const void *buf)
{
    unsigned long long pos = (unsigned long long)lba * ss;
    int bytes = count * ss, rc;
    if (writing) {
        FAIL_IF(part.start && (lba < part.start || lba + count > part.start + part.sectors),
                "FAT written outside the partition");
        writes++;
        if (write_error) {
            if (write_error == 3) return LOOP_ERR_WRITE_PROTECTED;
            if (write_error == 2) generation++;
            return -1;
        }
    }
    __asm__ volatile("int $0x80" : "=a"(rc) : "a"(180 + writing), "b"(0),
                     "c"(buf), "d"(bytes), "S"((u32)pos), "D"((u32)(pos >> 32)) : "memory");
    return rc == bytes ? 0 : -1;
}

Device *dev_find(const char *name)
{
    return !kstrcmp(name, device.name) ? &device : 0;
}

int dev_media_check(Device *d, u32 *gen)
{
    if (media_error) return media_error;
    d->sect_size = ss;
    d->total_sects = sectors;
    *gen = generation;
    return 0;
}

static int ioctl_mock(Device *d, int cmd, void *arg)
{
    return cmd == DEV_BLOCK_BACKING_STALE ? backing : -1;
}

int dev_blk_read_lba(Device *d, u32 lba, int count, void *buf)
{
    return transfer(0, lba, count, buf);
}

int dev_blk_write_lba(Device *d, u32 lba, int count, const void *buf)
{
    FAIL_IF(!part.start && kstrcmp(d->name, "ud0"), "loop through USB write");
    return transfer(1, lba, count, buf);
}

int loop_dev_lba_writable(int slot) { return image_type == FLAT_RW; }
int loop_dev_write_lba(int slot, u32 lba, u32 count, const void *buf)
{
    FAIL_IF(kstrcmp(device.name, "lo0"), "USB through loop write");
    return transfer(1, lba, count, buf);
}

static int listed;
static void visit(const VfsDirEntry *e, void *unused)
{
    if (!kstrcmp(e->name, "Long Name.txt")) listed |= 1;
    if (!kstrcmp(e->name, "東京.TXT")) listed |= 2;
    if (!kstrcmp(e->name, "日本.TXT")) listed |= 4;
    if (!kstrcmp(e->name, "HUGE.BIN") && e->size == (FF_FS_EXFAT ? 0x40000000u : 0x80000000u) &&
        e->size_hi[0] == FF_FS_EXFAT)
        listed |= 8;
}

static void prepare(void)
{
    ss = 512;
#if FF_FS_EXFAT
    sectors = 1u << 24;
    static BYTE work[65536];
    FATFS fs;
    FIL f;
    MKFS_PARM options = {.fmt = FM_EXFAT | FM_SFD, .au_size = 1 << 20};
    u32 gen;
    dev_media_check(&device, &gen);
    FAIL_IF(fatx_vol_take(VFS_DEV_USB, 0, 0, 0) != 0, "mkfs slot");
    FAIL_IF(f_mkfs("0:", &options, work, sizeof(work)), "exFAT format");
    FAIL_IF(f_mount(&fs, "0:", 1), "exFAT mount");
    FAIL_IF(f_open(&f, "0:/HUGE.BIN", FA_CREATE_ALWAYS | FA_WRITE) ||
            f_lseek(&f, 5ULL << 30) || f_size(&f) != (5ULL << 30) ||
            f_close(&f), "exFAT 5 GiB");
    f_mount(0, "0:", 0);
    fatx_vol_drop(0);
#else
    BYTE boot[512];
    FAIL_IF(transfer(0, 0, 1, boot), "read BPB");
    ss = boot[12] << 8;
    sectors = boot[17] ? 8192 : 70000;
#endif
    device.total_sects = device.sect_size = 0;
}

static int hd(VfsOps *v, int bits)
{
    const int drv = OS32_DRV_HDPART(1, 2);
    part = (struct fat_part){20160, 65535, 16, 63, 0};
    FAIL_IF(wrap_fat_format(drv) != -1, "format permission");
    allowed = 1;
    FAIL_IF(wrap_fat_format(1) != -10 || wrap_fat_format(0x109) != -10 ||
            wrap_fat_format(5) != -3, "format drive");
    part_error = -18;
    FAIL_IF(wrap_fat_format(drv) != -18, "format type");
    part_error = 0;
    FAIL_IF(wrap_fat_format(drv) != -10, "format small");
    part.sectors = 4193281;
    FAIL_IF(wrap_fat_format(drv) != -10, "format large");
    part.fat32 = bits == 32;
    part.sectors = part.fat32 ? 8388608 : 131072;
    device.total_sects = sectors = part.start + part.sectors + 1;
    device.sect_size = ss;
    device.name = "raw";
    busy = 1;
    FAIL_IF(wrap_fat_format(drv) != -17 || loads, "format busy");
    busy = 0;
    missing = 1;
    FAIL_IF(wrap_fat_format(drv) != -4 || writes, "format missing module");
    missing = 0;
    FAIL_IF(wrap_fat_format(drv) || wrap_fat_format(drv) || loads != 2, "format retry");
    int id = VFS_MOUNT_DEV_ENCODE(VFS_DEV_HD, drv);
    void *c = v->mount(id);
    u32 gen, base, len;
    FAIL_IF(!c || v->resource_check(c, &gen), "HD resource check");
    v->part_range(c, &base, &len);
    BYTE buf[1024];
    FAIL_IF(base != 20160 || len != part.sectors ||
            disk_read(0, buf, len, 1) != RES_PARERR ||
            disk_write(0, buf, len - 1, 2) != RES_PARERR, "HD end");
    FAIL_IF(v->write_file(c, "Long 日本.txt", "abc", 3) != 3, "HD write");
    v->umount(c);
    c = v->mount(id);
    FAIL_IF(!c || v->read_file(c, "Long 日本.txt", buf, 3) != 3 ||
            memcmp(buf, "abc", 3), "HD remount");
    v->umount(c);
    return 0;
}

int probe(void)
{
    FatxModuleApi api;
    fatx_module_init(&api);
    VfsOps *v = api.ops;
    int usb = VFS_MOUNT_DEV_ENCODE(VFS_DEV_USB, 0);
    int loop = VFS_MOUNT_DEV_ENCODE(VFS_DEV_LOOP, 0);
    device.name = "ud0";
    device.blk_write_u32 = dev_blk_write_lba;
    device.ioctl = ioctl_mock;
    ss = 512;
    BYTE label[512];
    FAIL_IF(transfer(0, 0, 1, label), "disk label");
    if (label[0] == 16 || label[0] == 32) return hd(v, label[0]);
    prepare();
    void *c = v->mount(usb);
    FAIL_IF(!c || v->block_size(c) < (u32)ss, "mount after media check");
    char buf[16];
    u32 gen;
    u64 size;
    VfsStat st;
    FAIL_IF(v->stat(c, "HUGE.BIN", &st) ||
            st.st_size != (FF_FS_EXFAT ? 5ULL << 30 : 0x80000000u) ||
            v->get_file_size(c, "HUGE.BIN", &size) || size != st.st_size, "large file");
#if !FF_FS_EXFAT
    FAIL_IF(v->read_file(c, "東京.TXT", buf, 16) != 3 || memcmp(buf, "dos", 3) ||
            v->read_file(c, "Long Name.txt", buf, 16) != 4 || memcmp(buf, "long", 4),
            "CP932 and LFN read");
    FAIL_IF(v->same_file(c, "Long Name.txt", "LONGNA~1.TXT") != 1 ||
            v->same_file(c, "Long Name.txt", "東京.TXT") != 0, "alias comparison");
#endif
    const char *invalid[] = {"a.", "a ", "a:b", "a\\b", "\xe0\x80\x81", "😀"};
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(*invalid); i++)
        FAIL_IF(v->write_file(c, invalid[i], "x", 1) != VFS_ERR_INVAL, "name rule");
    FAIL_IF(v->write_file(c, "日本.TXT", "new", 3) != 3 ||
            v->read_file(c, "日本.txt", buf, 16) != 3 || memcmp(buf, "new", 3),
            "Japanese write and read");
    FAIL_IF(v->same_file(c, "日本.TXT", "日本.txt") != 1 ||
            v->same_file(c, "日本.TXT", "HUGE.BIN") ||
            v->same_file(c, "日本.TXT", "absent"), "file identity");
    FAIL_IF(v->list_dir(c, "/", visit, 0, 0) || listed != (FF_FS_EXFAT ? 12 : 15),
            "directory spelling and size");
    FAIL_IF(v->mkdir(c, "New Dir") || v->same_file(c, "New Dir", "new dir") != 1 ||
            v->same_file(c, "New Dir", "日本.TXT") || v->rename(c, "New Dir", "renamed") ||
            v->rmdir(c, "renamed"), "directory operations");
    FAIL_IF(v->write_file(c, "Old Name.txt", "a", 1) != 1 ||
            v->write_file(c, "Target File.txt", "bb", 2) != 2 ||
            v->rename(c, "Old Name.txt", "Target File.txt") ||
            v->stat(c, "Old Name.txt", &st) != VFS_ERR_NOTFOUND ||
            v->read_file(c, "Target File.txt", buf, 16) != 1 || buf[0] != 'a', "long name replace");
    FAIL_IF(v->rename(c, "Target File.txt", "TARGET file.txt") ||
            v->read_file(c, "Target File.txt", buf, 16) != 1, "case-only rename");
    FAIL_IF(v->read_file(c, "TARGET file.txt/x", buf, 16) != VFS_ERR_NOTDIR, "file as directory");
#if !FF_FS_EXFAT
    FAIL_IF(v->write_file(c, "Much Longer.txt", "c", 1) != 1 ||
            v->rename(c, "MUCHLO~1.TXT", "By Alias.txt") || v->unlink(c, "BYALIA~1.TXT") ||
            v->stat(c, "By Alias.txt", &st) != VFS_ERR_NOTFOUND, "short alias");
#endif
    media_error = VFS_ERR_IO;
    FAIL_IF(v->resource_check(c, &gen) != VFS_ERR_IO || expired, "temporary media error");
    media_error = 0;
    FAIL_IF(v->resource_check(c, &gen), "media retry");
    generation++;
    FAIL_IF(v->resource_check(c, &gen) != VFS_ERR_STALE || expired != 1, "fatx media change");
    generation--;
    FAIL_IF(v->resource_check(c, &gen) != VFS_ERR_STALE || !v->is_mounted(c), "sticky stale");
    v->umount(c);
    device.name = "lo0";
    device.blk_write_u32 = 0;
    for (image_type = FLAT_RO; image_type <= D88; image_type++) {
        /* Read-only flat and D88 both lack LBA write permission. */
        c = v->mount(loop);
        FAIL_IF(!c || v->read_file(c, "日本.TXT", buf, 16) != 3, "readonly image read");
        writes = 0;
        FAIL_IF(v->write_file(c, "deny", "a", 1) != VFS_ERR_ROFS || writes, "readonly image");
        v->umount(c);
    }
    image_type = FLAT_RW;
    c = v->mount(loop);
    FAIL_IF(!c || v->write_file(c, "loop", "ok", 2) != 2, "loop write");
    write_error = 3;
    FAIL_IF(v->write_file(c, "deny", "x", 1) != VFS_ERR_ROFS, "write protected");
    write_error = 1;
    FAIL_IF(v->write_file(c, "fail", "x", 1) != VFS_ERR_IO || expired != 1 ||
            v->read_file(c, "loop", buf, 16) != 2 || memcmp(buf, "ok", 2), "write recovery");
    write_error = 2;
    FAIL_IF(v->write_file(c, "fail", "x", 1) != VFS_ERR_IO || expired != 2 ||
            v->resource_check(c, &gen) != VFS_ERR_STALE, "write media change");
    write_error = 0;
    v->umount(c);
    c = v->mount(loop);
    backing = 1;
    FAIL_IF(!c || v->resource_check(c, &gen) != VFS_ERR_STALE || expired != 3, "stale backing");
    v->umount(c);
    FAIL_IF(v->mount(loop), "stale mount");
    return 0;
}
