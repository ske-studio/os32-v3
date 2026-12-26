/* HDD installation design §3, §6. Invoke install and cdinst with the same
 * HDPREP_DRIVE_DESIGN「PM の最終反映」 covers partition failure at both entries.
 * Use a writable raw disk. Final P1-2 requires COMMIT failure at both command entries. */
#include "ls.h"
#include "host.h"
#include "../fail.h"
#include "ide_contract.h"
#include "install_apm.h"
#include "platform_install_boot.h"
#include "lib/crc32_core.inc"

KernelAPI *kapi;
static int not_tty(int fd) { return 0; }
enum { CAPACITY = PM_ROOT_START + 32768 };
static u32 reported_capacity = CAPACITY;
static u8 disk[CAPACITY][512], original[sizeof(disk)];
static int media_test, success, reuse;
static int read_error, residue, ordinary, replace, writes;
static int partition_failure, partition_writes;
static int reserve_failure, hd0_mounted;
static int commit_failure, commits, rescan_failure, aborts;
static const char *keys, *medium = "";
int install(int argc, char **argv, KernelAPI *api);
int cdinst(int argc, char **argv, KernelAPI *api);
void dbg_serial_init(KernelAPI *api) {}
void dbg_serial_puts(const char *s) {}
void dbg_serial_printf(const char *fmt, ...) {}
static void capture(u8 attr, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (media_test) print_attr(attr);
    print_args(fmt, ap);
    va_end(ap);
}
static int key(void) { if (!*keys) abort(); return *keys++; }
static int present(int unit) { if (!strcmp(medium, "before-hdd")) abort(); return (unit == 1 && strcmp(medium, "absent")) || (unit == 0 && !strcmp(medium, "multiple")); }
static int identify(int unit, void *buf)
{
    *(IdeInfo *)buf = (IdeInfo){.phys_sector_size=512, .total_sectors=reported_capacity};
    return unit != 1 || !strcmp(medium, "identify");
}
static int read_sector(int unit, u32 lba, void *buf)
{
    if (unit != 1 || lba >= CAPACITY || (read_error && lba == 37)) return OS32_ERR_IO;
    if (residue && !replace && lba > 37) abort();
    memcpy(buf, disk[lba], 512);
    return 0;
}
static int probe(int unit, u32 lba, u32 n, const void *bytes)
{
    if (unit != 1 || lba || n || bytes) abort();
    return !strcmp(medium, "denied");
}
static int begin(const InstallPlanV1 *p, u32 *h)
{
    ++ordinary;
    if (reserve_failure) {
        if (hd0_mounted) {
            disk[PM_ROOT_START][0] = 1;
            hd0_mounted = 0;
        }
        return OS32_ERR_IO;
    }
    *h = 1;
    return 0;
}
static int begin_replace(const InstallPlanV1 *p, u32 *h)
{
    if (p->original_table_sectors != 4 || p->raw_unit != 1 || p->capacity != CAPACITY ||
        p->sector_bytes != 512 || p->map.start_lba != 1 || p->boot_hfs.start_lba != PM_HFS_START ||
        p->root_ext2.start_lba != PM_ROOT_START || p->root_ext2.sectors != CAPACITY-PM_ROOT_START ||
        p->original_table_crc != crc32_core_final(crc32_core_update(CRC32_INIT, original, 2048)))
        abort();
    ++replace;
    *h = 1;
    return 0;
}
static int format(int unit, u32 start, u32 n)
{
    if (unit != 1 || start != PM_ROOT_START || n != CAPACITY-start-(reuse ? 4096 : 0)) abort();
    ++writes;
    disk[start][0] ^= 0xdb;
    return success || commit_failure || rescan_failure || partition_failure ? 0 : OS32_ERR_IO;
}
static int end(u32 h, u32 outcome)
{
    if (h != 1) abort();
    if (outcome == OS32_INSTALL_END_COMMIT) {
        ++commits;
        return success ? 0 : OS32_ERR_IO;
    }
    ++aborts;
    return commit_failure ? OS32_ERR_STALE : 0;
}
static int rescan(u32 h) { return rescan_failure ? OS32_ERR_IO : 0; }
static int write_sector(int unit, u32 lba, const void *buf)
{
    if (unit != 1 || lba >= CAPACITY) abort();
    ++partition_writes;
    if (partition_failure && lba == 1) return OS32_ERR_IO;
    memcpy(disk[lba], buf, 512);
    return 0;
}
static int sync_disk(void) { return 0; }
static int unmount_disk(const char *path) { return 0; }
static int mkdir_disk(const char *path)
{
    int fd = open_file_host(path+1, HOST_DIRECTORY);
    if (fd >= 0) return close(fd);
    return mkdir_host(path+1);
}
static int write_file(int fd, const void *buf, u32 n) { return write(fd, buf, n); }
static int count(int unit) { return unit == 1 && (hd0_mounted || !strcmp(medium, "mounted")); }
static int is_mounted(const char *path) { return hd0_mounted && !strcmp(path, "/hd0"); }
static const char *devname(const char *path) { return hd0_mounted && !strcmp(path, "/hd0") ? "hd1" : "fd0"; }
static int mount_disk(const char *p, const char *d, const char *fs) {
    if (!strcmp(p, "/hd0")) return 0;
    if (strcmp(p, "/cd0") || strcmp(d, "cd0") || strcmp(fs, "iso9660")) abort();
    return !strcmp(medium, "existing") ? -1 : 0;
}
static int stat_file(const char *p, OS32_Stat64 *s, u32 bytes)
{
    if (bytes != sizeof(OS32_Stat64)) return OS32_ERR_INVAL;
    if (host_is_directory(p+1)) {
        *s = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode=OS_S_IFDIR};
        return 0;
    }
    int size = file_size(p+1);
    if (size < 0) return OS32_ERR_NOTFOUND;
    *s = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode=OS_S_IFREG, .st_size_lo=size};
    return 0;
}
static int open_file(const char *p, int mode) { return mode == KAPI_O_RDONLY ? open_file_host(p+1, HOST_RDONLY) :
        open_file_host(p+1, HOST_OUTPUT); }
static int read_file(int fd, void *buf, u32 n) { return read(fd,buf,n); }
static int seek_file(int fd, int pos, int whence) { return lseek(fd,pos,whence); }
static void close_file(int fd) { close(fd); }
int os32_ls(const char *path, DirCallback cb, void *ctx)
{
    if (!strcmp(path, "/sys")) {
        DirEntry_Ext file = {0};
        kstrcpy(file.name, "shell.bin");
        file.size = strlen(file.name);
        cb(&file, ctx);
    }
    return 0;
}
/* HDD installation design §3: sectors on either side of the root cap. */
static int check_root_capacity(void)
{
    enum { boundary = 1 << 28, root_cap = boundary - PM_ROOT_START };
    const struct { u32 capacity, expected; } cases[] = {
        {boundary - 1, root_cap - 1}, {boundary, root_cap},
        {boundary + 1, root_cap}, {1024 * 2048, 1024 * 2048 - PM_ROOT_START},
    };
    KernelAPI api = {.ide_drive_present=present, .ide_identify=identify,
        .ide_read_sector=read_sector, .ide_write_sectors=probe, .dev_mount_count=count};
    disk[0][0] = 1; /* Foreign media: plan replacement after reading the table. */
    for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        InstTarget target = {0};
        reported_capacity = cases[i].capacity;
        if (platform_install_target(&api, &target) ||
            target.plan.media.root_ext2.sectors != cases[i].expected)
            return 1;
    }
    reported_capacity = CAPACITY;
    const InstallPlanPartitionV1 parts[] = {
        {1, 1, PM_MAP_SECTORS, 1}, {2, PM_HFS_START, PM_HFS_SECTORS, 2},
        {3, PM_ROOT_START, 8 * 2048, 3}
    };
    pm_apm_header(disk[0], CAPACITY);
    for (unsigned i = 0; i < 3; ++i) pm_apm_entry(disk[i+1], 3, &parts[i]);
    InstTarget target = {0};
    FAIL_IF(platform_install_target(&api, &target) || target.erase_needed ||
            target.plan.len != 8 * 2048, "pm-keep-short-root");
    return 0;
}
int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "root-capacity")) return check_root_capacity();
    if (argc != 4 && argc != 5) return 2;
    int cd = !strcmp(argv[1],"cdinst");
    medium = argv[2];
    reuse = !strcmp(medium, "reuse");
    success = reuse || !strcmp(medium, "success");
    if (!strcmp(medium, "small")) reported_capacity = 3;
    int foreign = !strcmp(medium,"foreign") || !strcmp(medium, "mounted");
    residue = !strcmp(argv[2],"residue");
    read_error = !strcmp(argv[2],"io");
    int approve = !strcmp(argv[3],"approve"), cancel = !strcmp(argv[3],"cancel");
    commit_failure = !strcmp(argv[3], "commit");
    rescan_failure = !strcmp(argv[3], "rescan");
    partition_failure = !strcmp(argv[3], "partition");
    approve |= commit_failure || rescan_failure || partition_failure;
    reserve_failure = !strcmp(argv[3], "reserve");
    if (reserve_failure) {
        hd0_mounted = !strcmp(medium, "mounted-apm");
        const InstallPlanPartitionV1 parts[] = {
            {1, 1, PM_MAP_SECTORS, 1}, {2, PM_HFS_START, PM_HFS_SECTORS, 2},
            {3, PM_ROOT_START, CAPACITY-PM_ROOT_START, 3}
        };
        pm_apm_header(disk[0], CAPACITY);
        for (unsigned i = 0; i < 3; ++i) pm_apm_entry(disk[i+1], 3, &parts[i]);
    } else if (reuse) {
        const InstallPlanPartitionV1 parts[] = {
            {1, 1, PM_MAP_SECTORS, 1}, {2, PM_HFS_START, PM_HFS_SECTORS, 2},
            {3, PM_ROOT_START, CAPACITY-PM_ROOT_START-4096, 3},
            {4, CAPACITY-4096, 2048, 2}, {5, CAPACITY-2048, 2048, 3}
        };
        pm_apm_header(disk[0], CAPACITY);
        for (unsigned i = 0; i < 5; ++i) pm_apm_entry(disk[i+1], 5, &parts[i]);
        memset(disk[CAPACITY-4096], 0x75, 4096*512);
    } else if (foreign) {
        pm_apm_header(disk[0], CAPACITY);
        memcpy(disk[1], "PM", 2);
        pm_put_word(disk[1]+4, 1);
    } else if (residue) disk[37][71] = 0x53;
    memcpy(original,disk,sizeof(disk));
    keys = cd ? (cancel ? "1\nx\nERASE\n" : approve ? "1\ny\nERASE\n" : "1\ny\nno\n")
              : (cancel ? "x\nERASE\n" : approve ? "y\nERASE\n" : "y\nno\n");
    media_test = argc == 5;
    if (media_test) keys = argv[4];
    KernelAPI api = {.version=KAPI_VERSION, .sys_isatty=not_tty, .kprintf=capture, .kbd_trygetchar=key,
        .mem_alloc=allocate, .mem_free=release, .ide_identify=identify, .ide_drive_present=present,
        .ide_read_sector=read_sector, .ide_write_sectors=probe, .dev_mount_count=count,
        .sys_is_mounted=is_mounted, .vfs_devname=devname, .sys_mount=mount_disk, .sys_stat64=stat_file,
        .sys_open=open_file, .sys_read=read_file, .sys_lseek=seek_file, .sys_close=close_file,
        .sys_mkdir=mkdir_disk, .vfs_sync=sync_disk, .sys_umount_checked=unmount_disk,
        .install_rescan=rescan, .ide_write_sector=write_sector, .sys_write=write_file,
        .install_begin=begin, .install_begin_replace=begin_replace, .ext2_format_at=format, .install_end=end};
    int rc = cd ? cdinst(0,NULL,&api) : install(0,NULL,&api);
    if (media_test) {
        if (reuse)
            FAIL_IF(memcmp(disk, original, PM_HFS_START*512) ||
                    memcmp(disk[CAPACITY-4096], original+(CAPACITY-4096)*512, 4096*512) ||
                    partition_writes != PM_HFS_SECTORS, "pm-preserved-partitions");
        if (success) return rc || ordinary != 1 || writes != 1 || commits != 1;
        if (memcmp(disk, original, sizeof(disk)) || ordinary || replace || writes) return 3;
        return rc;
    }
    if (reserve_failure) {
        if (ordinary != 1 || replace || writes || hd0_mounted) return 3;
        return rc;
    }
    if (!approve || read_error) {
        if (memcmp(disk,original,sizeof(disk)) || ordinary || replace || writes) return 3;
        return rc != (read_error || !strcmp(argv[3], "error"));
    }
    return rc != 1 || commits != commit_failure || aborts != !rescan_failure ||
           (partition_failure && partition_writes != 2) || writes != 1 || replace != (foreign || residue) ||
           ordinary != !(foreign || residue);
}
