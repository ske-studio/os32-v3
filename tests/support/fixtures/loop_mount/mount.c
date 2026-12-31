/* The disk and clock are synthetic. Both filesystems, the VFS descriptors
 * retained by losetup, and the PC-98 geometry resolver are the product code. */
#include "../fail.h"
#include "boot_names.h"
#include "bootinfo.h"
#include "dev.h"
#include "ext2.h"
#include "ext2_medium_contract.h"
#include "sys/dev/block/loop_dev.h"
#include "os32_kapi_shared.h"
#include "platform_device.h"
#include "kstring.h"
#include "kmalloc.h"
#include "vfs.h"
#include "vfs_stdin.h"
#include "fd_redirect.h"
#include "pc98pt.h"
#include "isofs/iso9660.h"

#define SECTORS 4096
static u8 disk[SECTORS][512];
static u8 backing[320 * 512];
static u8 payload[17 * EXT2_BLOCK_SIZE + 37];
static u8 readback[sizeof(payload)];
static u32 heap[KHEAP_SIZE / sizeof(u32)];
volatile u32 tick_count;
extern void write_gui_raw(const u32 *value);

static int cd_read(Device *dev, int lba, int count, void *buf)
{
    u8 *p = buf;
    if (lba != ISO_PVD_LBA || count != 1) return -1;
    kmemset(p, 0, ISO_SECTOR_SIZE);
    p[0] = ISO_PVD_TYPE_PRIMARY;
    kmemcpy(p + 1, ISO_PVD_MAGIC, 5);
    p[6] = ISO_PVD_VERSION;
    p[ISO_PVD_VOLUME_SIZE] = 32;
    p[ISO_PVD_BLOCK_SIZE + 1] = ISO_SECTOR_SIZE >> 8;
    p[ISO_PVD_ROOT_REC] = ISO_ROOT_REC_LEN;
    p[ISO_PVD_ROOT_REC + ISO_DR_EXTENT] = 20;
    p[ISO_PVD_ROOT_REC + ISO_DR_DATA_LEN + 1] = ISO_SECTOR_SIZE >> 8;
    p[ISO_PVD_ROOT_REC + ISO_DR_FLAGS] = ISO_FLAG_DIRECTORY;
    return 0;
}

static int trace_hd;
static void hd_request(int write, int lba, int count)
{
    if (!trace_hd) return;
    u32 request[3] = {write, lba, count};
    for (int i = 0; i < 3; i++) write_gui_raw(&request[i]);
}

static int disk_read(Device *d, int lba, int n, void *dst)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    hd_request(0, lba, n);
    kmemcpy(dst, disk[lba], n * 512);
    return 0;
}

static int disk_write(Device *d, int lba, int n, const void *src)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    hd_request(1, lba, n);
    kmemcpy(disk[lba], src, n * 512);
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
    *heads = 4;
    *spt = 8;
    return BOOTINFO_GEOM_BIOS;
}
u32 ext2_current_time(void) { return 12345; }
void kprintf(u8 attr, const char *fmt, ...) {}

int discard_messages, usb_discard_messages, sync_failures;
void console_printf(u8 attr, const char *fmt, ...)
{
    if (!kstrcmp(fmt, "umount: %s: backing file lost, discarded unwritten changes\n"))
        discard_messages++;
    if (!kstrcmp(fmt, "umount: %s: device removed or medium changed, discarded unwritten changes\n"))
        usb_discard_messages++;
    if (!kstrcmp(fmt, "%s: sync failed\n")) {
        __builtin_va_list args;
        __builtin_va_start(args, fmt);
        if (!kstrcmp(__builtin_va_arg(args, const char *), "ud0")) sync_failures++;
        __builtin_va_end(args);
    }
}

extern int shell_loop_lifecycle(char *image);

/* Keep less than one bitmap block available on the mounted loop. */
static int low_heap_writes(void)
{
    const char *path = "/lo2/data";
    const char *new_path = "/lo2/absent";
    const char *renamed = "/lo2/moved";
    const char *spare = "/lo2/spare";
    OS32_Stat st;
    if (vfs_write(spare, "x", 1) < 0) return 16;
    int fd = vfs_open(path, O_WRONLY);
    if (fd < 0) return 16;
    void *held = kmalloc(kmalloc_free() - 128);
    if (!held || kmalloc_free() >= EXT2_BLOCK_SIZE) return 16;
    int trunc = vfs_open(path, O_WRONLY | O_TRUNC);
    if (trunc < 0) return 17;
    vfs_close(trunc);
    if (vfs_stat(path, &st) || st.st_size != 0) return 17;
    if (vfs_write_fd(fd, "new", 3) != 3 ||
        vfs_read(path, readback, 3) != 3 || memcmp(readback, "new", 3)) return 18;
    vfs_close(fd);
    int created = vfs_open(new_path, O_WRONLY | O_CREAT | O_EXCL);
    if (created < 0) return 18;
    vfs_close(created);
    if (vfs_rm(new_path) || vfs_write(new_path, "new", 3) < 0 ||
        vfs_read(new_path, readback, 3) != 3 || memcmp(readback, "new", 3) ||
        vfs_rm(new_path) || vfs_write(path, payload, sizeof(payload)) < 0) return 18;
    if (vfs_rename(spare, renamed) || vfs_read(renamed, readback, 1) != 1 ||
        readback[0] != 'x' || vfs_rm(renamed) ||
        vfs_stat(renamed, &st) != VFS_ERR_NOTFOUND) return 19;
    kfree(held);
    /* The caller remounts and compares all payload bytes. */
    return 0;
}

/* Two registered devices have different query results and mount order. */
static int queries, syncs, sync_result, query_result;
static int contexts[2];

static int backing_query(Device *dev, int cmd, void *arg)
{
    if (cmd == DEV_BLOCK_MOUNTED || cmd == DEV_BLOCK_UNMOUNTED) return -1;
    if (cmd != DEV_BLOCK_BACKING_STALE || arg) __builtin_trap();
    queries++;
    return dev->bus_id == 1 ? query_result : 0;
}

static void *backing_mount(int encoded)
{
    return &contexts[VFS_MOUNT_DEV_ID(encoded)];
}

static void backing_umount(void *ctx) {}
static int backing_mounted(void *ctx) { return 1; }
static int backing_sync(void *ctx)
{
    syncs++;
    return sync_result;
}

static int probe_checked_lookup(void)
{
    static Device stale = {.name = "lo1", .bus_id = 1, .ioctl = backing_query};
    static Device live = {.name = "lo0", .ioctl = backing_query};
    static VfsOps fs = {.name = "backing", .mount = backing_mount,
                        .umount = backing_umount, .is_mounted = backing_mounted, .sync = backing_sync};
    dev_init();
    if (dev_register(&stale) || dev_register(&live) || vfs_register_fs(&fs) ||
        vfs_mount("/hd0/", "lo0", "backing") || vfs_mount("/media", "lo1", "backing"))
        return 40;
    query_result = 1;
    sync_result = VFS_ERR_NOSPC;
    if (kstrcmp(vfs_devname("/hd0"), "lo0") || kstrcmp(vfs_devname("/media/"), "lo1") ||
        *vfs_devname("/hd0/child") || vfs_umount_checked("/hd0/child") != VFS_ERR_NOTFOUND ||
        syncs || queries) return 40;
    if (vfs_umount_checked("/hd0") != sync_result || queries != 1 ||
        discard_messages || !vfs_is_mounted("/hd0/")) return 40;
    query_result = -1;
    if (vfs_umount_checked("/media") != sync_result || queries != 2 ||
        !vfs_is_mounted("/media")) return 40;
    query_result = 3;  /* 1 = lost backing file, 2 = removed USB medium. */
    if (vfs_umount_checked("/media") != sync_result || !vfs_is_mounted("/media"))
        return 40;
    stale.ioctl = 0;
    if (vfs_umount_checked("/media") != sync_result || dev_unregister(&stale) ||
        vfs_umount_checked("/media") != sync_result || queries != 3 ||
        !vfs_is_mounted("/media") || discard_messages) return 40;
    stale.ioctl = backing_query;
    query_result = 1;
    if (dev_register(&stale) || vfs_umount_checked("/media/") || queries != 4 ||
        discard_messages != 1 || vfs_is_mounted("/media")) return 40;
    sync_result = 0;
    if (vfs_umount_checked("/hd0") || queries != 4 || discard_messages != 1 ||
        *vfs_devname("/hd0/") || vfs_mount("//", "lo0", "backing")) return 40;
    int before = syncs;
    return vfs_umount_checked("/") == VFS_ERR_BUSY && before == syncs && queries == 4 ? 0 : 40;
}

int probe(void)
{
    static Device hd = {.name = "hd0", .ioctl = disk_ioctl, .blk_read = disk_read, .blk_write = disk_write};
    static Device cd = {.name = "cd0", .sect_size = ISO_SECTOR_SIZE,
                        .total_sects = 32, .blk_read = cd_read};
    int type, unit;
    char name[] = "lo0", prefix[] = "/lo0", path[] = "/hd0/img0.img";
    char file[] = "/lo0/new.txt", value[] = "loop0", result[sizeof(value)];
    kmalloc_init(heap, sizeof(heap));
    disk[1][PC98PT_OFF_MID] = PC98PT_MID_BOOTABLE;
    disk[1][PC98PT_OFF_SID] = PC98PT_SID_OS32;
    disk[1][PC98PT_OFF_SCYL] = 1;
    disk[1][PC98PT_OFF_ECYL] = 126;
    pc98_boot_names_bind();
    dev_bind_raw_disk(0, &hd);
    dev_register(&hd);
    loop_dev_init();
    ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops);
    ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_loop_ops);
#ifdef STORAGE_PROBE
    extern int probe_storage(void);
    return probe_storage();
#endif
#ifdef GFX2_ABI_PROBE
    extern int probe_shlib(void);
    if (ext2_init() || ext2_format(0, 4000) || vfs_mount("/", "hd0", "ext2")) return 1;
    return probe_shlib();
#endif
#ifdef LOOKUP_PROBE
    return probe_checked_lookup();
#endif
#ifdef ISO_MEDIA_PROBE
    extern int probe_iso_media(void);
    return probe_iso_media();
#endif
#ifdef HD_TRACE
    trace_hd = 1;
#endif
    if (ext2_init() || ext2_format(0, 4000) || vfs_mount("/hd0", "hd0", "ext2")) return 1;
#ifdef BLOCK4_PROBE
    extern const u8 loop4[1048576];
    if (vfs_write(path, loop4, sizeof(loop4)) < 0 || loop_dev_attach(path, 0)) return 49;
    extern unsigned pages_used;
    u32 used = kmalloc_used();
    for (int i = 0; i < 2; i++) {
        /* The kernel heap holds only the context; the blocks are in pages. */
        if (vfs_mount(prefix, name, "ext2") || kmalloc_used() - used > 8 * 1024 || !pages_used) return 50;
        if (!i && vfs_write(file, value, sizeof(value)) < 0) return 51;
        if (vfs_read(file, result, sizeof(result)) != sizeof(value) ||
            memcmp(value, result, sizeof(value)) || vfs_umount_checked(prefix) ||
            kmalloc_used() != used || pages_used) return 52;
    }
    loop_dev_detach(0);
    return 0;
#endif
#ifdef FLAT_PROBE
    extern const u8 disc[DISC_SIZE];
    static u8 image[1474560];
    u8 sector[512], heads, spt;
    u16 cyls, bps;
    u32 total;
    if (vfs_write("/hd0/disc.iso", disc, sizeof(disc)) < 0 ||
        loop_dev_attach("/hd0/disc.iso", 0) || loop_dev_is_writable(0) ||
        loop_dev_get_format(0) != LOOP_FMT_FLAT || vfs_register_fs(&iso9660_ops) ||
        vfs_mount("/loop", "lo0", "iso9660") ||
        vfs_read("/loop/NOTE.TXT", sector, sizeof(sector)) != 9 ||
        memcmp(sector, "loop disc", 9) || vfs_umount_checked("/loop")) FAIL("loop ISO");
    loop_dev_detach(0);

    static u8 raw_cd[DISC_SIZE / ISO_SECTOR_SIZE][2352];
    static u8 data[20 * ISO_SECTOR_SIZE];
    for (u32 i = 0; i < DISC_SIZE / ISO_SECTOR_SIZE; i++) {
        kmemset(raw_cd[i] + 1, 0xff, 10);
        raw_cd[i][15] = 1;
        kmemcpy(raw_cd[i] + 16, disc + i * ISO_SECTOR_SIZE, ISO_SECTOR_SIZE);
    }
    if (vfs_write(path, raw_cd, sizeof(raw_cd)) < 0 || loop_dev_attach(path, 0) ||
        loop_dev_get_format(0) != LOOP_FMT_CD || loop_dev_is_writable(0) ||
        vfs_mount("/loop", "lo0", "iso9660") ||
        vfs_read("/loop/NOTE.TXT", sector, sizeof(sector)) != 9 ||
        memcmp(sector, "loop disc", 9) || vfs_umount_checked("/loop")) FAIL("loop CD raw");
    loop_dev_detach(0);

    const OS32_LoopCdMap map = {3, {
        {0, 16, {16, 0}, 2352},
        {16, 1, {20 * 2352 + 16, 0}, 2352},
        {17, 15, {17 * 2352 + 16, 0}, 2352}
    }};
    if (loop_dev_attach_cd(path, 0, &map) || loop_dev_read_lba(0, 10, 20, data) ||
        memcmp(data, disc + 10 * ISO_SECTOR_SIZE, 6 * ISO_SECTOR_SIZE) ||
        memcmp(data + 6 * ISO_SECTOR_SIZE, disc + 20 * ISO_SECTOR_SIZE, ISO_SECTOR_SIZE) ||
        memcmp(data + 7 * ISO_SECTOR_SIZE, disc + 17 * ISO_SECTOR_SIZE, 13 * ISO_SECTOR_SIZE))
        FAIL("loop CD map");
    loop_dev_detach(0);

    image[1048576] = 0xa5;
    if (vfs_write(path, image, 1048576 + 512 + 1) < 0 || loop_dev_attach(path, 0) ||
        loop_dev_get_format(0) != LOOP_FMT_FLAT || !loop_dev_is_writable(0) ||
        loop_dev_get_geometry(0, &cyls, &heads, &spt, &bps, &total) ||
        cyls != 1 || heads != 64 || spt != 32 || bps != 512 || total != 2049 ||
        loop_dev_read_lba(0, 2048, 1, sector) || sector[0] != 0xa5 ||
        loop_dev_read_lba(0, 2049, 1, sector) >= 0) FAIL("flat capacity");
    loop_dev_detach(0);

    if (vfs_write(path, image, sizeof(image)) < 0 || loop_dev_attach(path, 0) ||
        loop_dev_get_format(0) != LOOP_FMT_RAW ||
        loop_dev_get_geometry(0, &cyls, &heads, &spt, &bps, &total) ||
        cyls != 80 || heads != 2 || spt != 18 || bps != 512 || total != 2880) FAIL("RAW geometry");
    /* The shell that ran losetup exits; another open then takes a free FD. */
    vfs_close_owned(res_owner_get());
    int other = vfs_open("/hd0/disc.iso", 0);
    if (other < 0) FAIL("other file");
    if (loop_dev_read_lba(0, 2048, 1, sector) || sector[0] != 0xa5) FAIL("loop after shell exit");
    vfs_close(other);
    loop_dev_detach(0);
    if (vfs_umount_checked("/hd0")) FAIL("loop FD release");
    return 0;
#endif
#ifdef HD_TRACE
    for (unsigned i = 0; i < sizeof(payload); i++) payload[i] = (u8)i;
    if (vfs_write("/hd0/data", payload, sizeof(payload)) < 0 ||
        vfs_umount_checked("/hd0") || vfs_mount("/hd0", "hd0", "ext2")) return 20;
    int fd = vfs_open("/hd0/data", 0);
    if (fd < 0 || vfs_seek(fd, 13 * EXT2_BLOCK_SIZE + 13, 0) < 0 ||
        vfs_read_fd(fd, readback, 91) != 91 ||
        memcmp(readback, payload + 13 * EXT2_BLOCK_SIZE + 13, 91))
        return 21;
    vfs_close(fd);
    if (vfs_umount_checked("/hd0") || vfs_mount("/hd0", "hd0", "ext2")) return 20;
    if (vfs_read("/hd0/data", readback, sizeof(payload)) != sizeof(payload) ||
        memcmp(readback, payload, sizeof(payload))) return 21;
    if (vfs_umount_checked("/hd0")) return 20;
    trace_hd = 0;
    Device other = hd;
    other.name = "hd1";
    dev_bind_raw_disk(1, &other);
    u32 untouched = 123;
    if (dev_register(&other) || vfs_mount("/", "hd1", "ext2") ||
        ext2_hd0_root_lba(&untouched) != VFS_ERR_NOMOUNT || untouched != 123) return 43;
    return 0;
#endif
#ifdef BACKING_PROBE
    extern int probe_session(void), probe_fat(void);
    int rc = probe_session();
    return rc ? rc : probe_fat();
#endif
    if (vfs_dev_parse("lo4", &type, &unit) != VFS_ERR_INVAL ||
        vfs_dev_parse("lo00", &type, &unit) != VFS_ERR_INVAL) return 2;
    for (int i = 0; i < 4; i++) {
        name[2] = prefix[3] = path[8] = '0' + i;
        if (vfs_dev_parse(name, &type, &unit) || type != VFS_DEV_LOOP || unit != i) return 2;
        if (vfs_dev_mount_count(OS32_DRV_LOOP(i)) != 0) return 3;
        if (vfs_write(path, backing, sizeof(backing)) < 0) return 4;
        if (i == 0) {
            int rc = shell_loop_lifecycle(path);
            if (rc) return rc;
        }
        if (loop_dev_attach(path, i)) return 4;
        if (i == 0 && loop_dev_attach(path, 1) != LOOP_ERR_BUSY) return 11;
        if (vfs_umount_checked("/hd0") != VFS_ERR_BUSY) return 12;
        if (ext2_format(OS32_DRV_LOOP(i), 2880) || vfs_mount(prefix, name, "ext2")) return 5;
        if (vfs_dev_mount_count(OS32_DRV_LOOP(i)) != 1 || vfs_dev_mount_count(0) != 1) return 3;
        if (ext2_format(OS32_DRV_LOOP(i), 2880) != EXT2_ERR_BUSY ||
            ext2_format_at(OS32_DRV_LOOP(i), 0, 320) != EXT2_ERR_BUSY) return 13;
        loop_dev_detach(i);
        if (!loop_dev_status(i, 0, 0)) return 14;
        if (vfs_mount("/alias", name, "ext2") != VFS_ERR_EXIST) return 6;
    }
    dev_register(&cd);
    u32 before_iso = kmalloc_free();
    if (vfs_register_fs(&iso9660_ops) || vfs_mount("/cd", "cd0", "iso9660")) return 15;
    u32 available = kmalloc_free();
    if (before_iso - available < ISO_RA_BYTES + sizeof(Iso9660Ctx)) return 15;
    write_gui_raw(&available);
    /* Cross direct/indirect and partial-block boundaries on a nested write. */
    for (unsigned i = 0; i < sizeof(payload); i++) payload[i] = (u8)(i + i / 256);
    if (vfs_write("/lo2/data", payload, sizeof(payload)) < 0) return 7;
    for (int i = 0; i < 4; i++) {
        file[3] = value[4] = '0' + i;
        if (vfs_write(file, value, sizeof(value)) < 0) return 7;
    }
    OS32_FsInfo info;
    struct { OS32_FsInfo value; u32 guard; } extended = {.guard = 0xfeed};
    if (vfs_fs_info(NULL, 0, NULL, sizeof(info)) != VFS_ERR_INVAL ||
        vfs_fs_info(NULL, 0, &info, 287) != VFS_ERR_INVAL ||
        vfs_fs_info(NULL, 0, &extended.value, sizeof(extended)) ||
        extended.value.size != sizeof(info) || extended.guard != 0xfeed) return 49;
    for (int i = 0; i < 6; i++)
        if (vfs_fs_info(NULL, i, &info, sizeof(info)) || !info.dev[0]) return 45;
    if (vfs_fs_info(NULL, 6, &info, sizeof(info)) != VFS_ERR_NOTFOUND ||
        vfs_fs_info("/cd", 0, &info, sizeof(info)) || info.free_blocks ||
        vfs_fs_info("/lo0/fill", 0, &info, sizeof(info)) || kstrcmp(info.dev, "lo0") ||
        info.part_start || info.part_sectors || info.block_size != 1024 ||
        info.total_blocks <= info.free_blocks) return 46;
    static u8 fill[100 * 1024];
    int out = vfs_open("/lo0/fill", O_CREAT | O_WRONLY);
    u32 free_before = info.free_blocks;
    if (vfs_write_fd(out, fill, sizeof(fill)) != sizeof(fill) ||
        vfs_fs_info("/lo0", 0, &info, sizeof(info)) ||
        free_before - info.free_blocks != 101) return 47;
    int part = vfs_write_fd(out, fill, sizeof(fill));
    if (part <= 0 || part >= (int)sizeof(fill) ||
        vfs_write_fd(out, fill, 1) != VFS_ERR_NOSPC) return 48;
    vfs_close(out);
    int low_heap_rc = low_heap_writes();
    if (low_heap_rc) return low_heap_rc;
    for (int i = 0; i < 4; i++) {
        name[2] = prefix[3] = file[3] = value[4] = '0' + i;
        if (vfs_umount_checked(prefix) || vfs_dev_mount_count(OS32_DRV_LOOP(i)) != 0) return 3;
        if (vfs_mount(prefix, name, "ext2") || vfs_read(file, result, sizeof(result)) != sizeof(value) ||
            kstrncmp(result, value, sizeof(value))) return 8;
        if (i == 2 && (vfs_read("/lo2/data", readback, sizeof(readback)) != sizeof(payload) ||
                       memcmp(readback, payload, sizeof(payload)))) return 8;
        if (vfs_umount_checked(prefix)) return 9;
        loop_dev_detach(i);
        if (vfs_mount(prefix, name, "ext2") != VFS_ERR_IO) return 10;
    }
    u32 base = 123;
    if (ext2_hd0_root_lba(&base) != VFS_ERR_NOMOUNT || base != 123 ||
        vfs_umount_checked("/hd0") || vfs_mount("/", "hd0", "ext2")) return 43;
    /* Changing the table after mount must not change the reported base. */
    disk[1][PC98PT_OFF_SCYL] = 2;
    if (ext2_hd0_root_lba(&base) || base != 32) return 43;
    return 0;
}

/* A regular file descriptor must never dispatch to terminal I/O. */
int res_owner_get(void) { return 1; }
int input_getchar_kapi(void) { __builtin_trap(); }
int fd_is_redirected(int fd) { __builtin_trap(); }
int fd_redirect_read(int fd, void *buf, u32 size) { __builtin_trap(); }
int fd_redirect_write(int fd, const void *buf, u32 size) { __builtin_trap(); }
void console_write(const char *buf, u32 size, u8 color) { __builtin_trap(); }
VfsStdinRead *exec_stdin_state(void) { __builtin_trap(); }
