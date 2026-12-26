/* HDD installation design §6 P1-1. Run install's normal entry with the same
 * raw image, keys and installation files for the baseline and candidate. */
#include "ls.h"
#include "host.h"
#include "lib/bootjson.h"
#include "../fail.h"
#include "ide_contract.h"
#include "userland/system/inst_hdd.h"

KernelAPI *kapi;
static int not_tty(int fd) { return 0; }

enum { SECTORS = 40960, FILE_BYTES = 512 };
static u8 image[SECTORS][512];
static const char *scenario, *keys;
static int source_read, mounted, shell_copied, writing_shell;
static int package, from_cd, syncs, attached;

static int raw_open(const char *dev, int write_mode, u32 *sectors)
{
    if (write_mode || mounted) abort();
    *sectors = 8192;
    return strcmp(dev, "hd0p2") ? 0 : -1;
}

static int raw_io(int writing, u32 sector, u32 count, void *buf)
{
    if (writing || sector != 2 || count != 2) abort();
    memcpy(buf, image[512*64+2], 1024);
    return 0;
}

static int detach(const char *path)
{
    if (strcmp(path, "/hd0") || !mounted || !shell_copied || syncs != 1) abort();
    mounted = 0;
    return 0;
}
int cdinst(int argc, char **argv, KernelAPI *api);
void dbg_serial_init(KernelAPI *api) {}
void dbg_serial_puts(const char *s) {}
void dbg_serial_printf(const char *fmt, ...) {}
int install(int argc, char **argv, KernelAPI *api);

static void capture(u8 attr, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    print_attr(attr);
    print_args(fmt, ap);
    va_end(ap);
}
static int key(void) { if (!*keys) abort(); return *keys++; }
static int present(int unit) { return unit == 0 && strcmp(scenario, "absent"); }
static int identify(int unit, void *buf)
{
    IdeInfo *info = buf;
    kstrcpy(info->model, "Fixture");
    info->size_mb = SECTORS / 2048;
    info->total_sectors = SECTORS;
    return !strcmp(scenario, "identify");
}
static int geom(int unit, HddGeom *g)
{
    if (!strcmp(scenario, "before-hdd")) abort();
    *g = (HddGeom){.ata_present=1, .ata_total=SECTORS, .addr_mode=HDPREP_AMODE_LBA28,
        .bios_queried=1, .bios_valid=1, .bios_cyl=640, .bios_heads=4,
        .bios_spt=16, .bios_seclen=512};
    if (from_cd && !strcmp(scenario, "absent")) g->ata_present = 0;
    return from_cd && !strcmp(scenario, "identify") ? -1 : 0;
}
static int read_sector(int unit, u32 lba, void *buf)
{
    if (!strcmp(scenario, "before-hdd") || unit || lba >= SECTORS) abort();
    if (!strcmp(scenario, "io")) return OS32_ERR_IO;
    memcpy(buf, image[lba], 512);
    return 0;
}
static int write_sector(int unit, u32 lba, const void *buf)
{
    if (unit || lba >= SECTORS) abort();
    memcpy(image[lba], buf, 512);
    return 0;
}
static int probe(int unit, u32 lba, u32 count, const void *p)
{
    if (unit || count || p) abort();
    return 0;
}
static int format(int unit, u32 lba, u32 n)
{
    if (unit || lba >= SECTORS || n > SECTORS-lba) abort();
    FAIL_IF(!strcmp(scenario, "reuse") && (lba != 32*64 || n != 384*64), "pc98-root-range");
    memset(image[lba], 0xfa, 512);
    return 0;
}
static int stat_file(const char *path, OS32_Stat64 *st, u32 bytes)
{
    if (bytes != sizeof(OS32_Stat64)) return OS32_ERR_INVAL;
    if (!from_cd && (!strcmp(scenario, "absent") || !strcmp(scenario, "identify"))) abort();
    if (!strcmp(scenario, "media")) return -1;
    if (!strncmp(path, "/cd0/", 5)) {
        if (host_is_directory(path+1)) {
            *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode=OS_S_IFDIR};
            return 0;
        }
        int size = file_size(path+1);
        if (size < 0) return -1;
        *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode=OS_S_IFREG, .st_size_lo=size};
        return 0;
    }
    if (attached && host_is_directory(path + 1)) {
        *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode=OS_S_IFDIR};
        return 0;
    }
    if (!strcmp(path, "/hd0/sys/shell.bin") && !shell_copied) return -1;
    *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode=OS_S_IFREG, .st_size_lo=FILE_BYTES};
    return 0;
}
int os32_ls(const char *path, DirCallback cb, void *ctx)
{
    if (!strcmp(path, "/sys")) {
        DirEntry_Ext file = {0};
        kstrcpy(file.name, "shell.bin");
        file.size = FILE_BYTES;
        cb(&file, ctx);
    }
    return 0;
}
static int open_file(const char *path, int mode)
{
    if (!strncmp(path, "/cd0/", 5)) {
        package = open_file_host(path+1, HOST_RDONLY);
        return package >= 0 ? 3 : -1;
    }
    if (!strcmp(scenario, "split") && !strcmp(path, "/hd0/etc/system.cfg"))
        return mode == KAPI_O_RDONLY ? OS32_ERR_NOTFOUND : open_file_host("cfg", HOST_OUTPUT);
    if (!strcmp(scenario, "split") && !strncmp(path, "/hd0/usr/", 9) && !attached) abort();
    if (mode != KAPI_O_RDONLY && !strcmp(path, "/hd0/data/tail.bin"))
        return open_file_host("tail.bin", HOST_OUTPUT);
    if (mode == KAPI_O_RDONLY) { source_read = 0; return 1; }
    writing_shell = !strcmp(path, "/hd0/sys/shell.bin");
    return 2;
}
static int read_file(int fd, void *buf, u32 n)
{
    if (fd == 3) return read(package, buf, n);
    if (fd != 1 || n < FILE_BYTES) abort();
    if (source_read) return 0;
    memset(buf, 0xab, FILE_BYTES);
    source_read = 1;
    return FILE_BYTES;
}
static int write_file(int fd, const void *buf, u32 n)
{
    if (fd >= 3) return write(fd, buf, n);
    if (fd != 2) abort();
    if (writing_shell) shell_copied = 1;
    return n;
}
static int mount_disk(const char *path, const char *dev, const char *fs)
{
    if (!strcmp(path, "/hd0")) {
        if (syncs && strcmp(dev, "hd0p1")) abort();
        mounted = 1;
        return 0;
    }
    if (!strcmp(path, "/hd0/usr")) {
        if (!mounted || syncs != 1 || strcmp(dev, "hd0p3")) abort();
        attached = 1;
        return 0;
    }
    if (strcmp(path, "/cd0") || strcmp(dev, "cd0") || strcmp(fs, "iso9660")) abort();
    return !strcmp(scenario, "existing") ? -1 : 0;
}
static const char *devname(const char *path) { return !strcmp(path, "/") ? "fd0" : "hd0"; }
static int mount_count(int unit) { return mounted; }
static int is_mounted(const char *path) { return mounted; }
static int mkdir_disk(const char *path)
{
    if (!attached || !strcmp(path, "/hd0") || !strcmp(path, "/hd0/usr")) return 0;
    if (host_is_directory(path + 1)) return OS32_ERR_EXIST;
    return mkdir_host(path + 1);
}

static void check_config(const char *dev)
{
    char cfg[128], value[16];
    int fd = open_file_host("cfg", HOST_RDONLY);
    int n = read(fd, cfg, sizeof(cfg));
    FAIL_IF(n <= 0 || close(fd) ||
            bootjson_get(cfg, n, "USRDEV", value, sizeof(value)) != 1 || strcmp(value, dev) ||
            bootjson_get(cfg, n, "USRSKIP", value, sizeof(value)) != 1 || strcmp(value, "0"),
            "pc98-boot-config");
}
static int sync_ok(void) { syncs++; return 0; }
static void init(void) {}
static void close_file(int fd) { if (fd >= 3) close(fd); }
static int seek_file(int fd, int pos, int whence) { return lseek(package, pos, whence); }

int main(int argc, char **argv)
{
    if (argc < 3 || argc > 5) return 2;
    scenario = argv[1];
    keys = !strcmp(scenario, "cancel") ? "x\nERASE\n" :
           !strcmp(scenario, "erase") ? "y\nno\n" : "y\nERASE\n";
    from_cd = argc >= 4;
    if (from_cd) keys = !strcmp(scenario, "cancel") ? "1\nx\nERASE\n" :
                        !strcmp(scenario, "erase") ? "1\ny\nno\n" : "1\ny\nERASE\n";
    if (argc == 5) keys = argv[4];
    image[0][510] = 0x55;
    image[0][511] = 0xaa;
    int split = !strcmp(scenario, "split");
    if (split || !strcmp(scenario, "reuse")) {
        int fd = open_file_host(argv[2], HOST_RDONLY);
        if (fd < 0 || read(fd, image, sizeof(image)) != sizeof(image) || close(fd)) abort();
        keys = split ? "2\ny" : "y\nno\n";
    }
    KernelAPI api = {.version=KAPI_VERSION, .sys_lseek=seek_file, .sys_isatty=not_tty, .kprintf=capture, .kbd_trygetchar=key, .mem_alloc=allocate,
        .mem_free=release, .ide_init=init, .ide_drive_present=present, .ide_identify=identify,
        .ide_read_sector=read_sector, .ide_write_sector=write_sector, .ide_write_sectors=probe,
        .hdd_geom_info=geom, .ext2_format_at=format, .sys_stat64=stat_file, .sys_open=open_file,
        .sys_read=read_file, .sys_write=write_file, .sys_close=close_file, .sys_mount=mount_disk,
        .vfs_devname=devname, .dev_mount_count=mount_count, .sys_is_mounted=is_mounted,
        .ext2_raw_open=raw_open, .ext2_raw_io=raw_io, .sys_umount_checked=detach,
        .sys_mkdir=mkdir_disk, .vfs_sync=sync_ok};
    char *args[] = {"cdinst", "-u", argv[3]};
    int rc = from_cd ? cdinst(split ? 3 : 0, args, &api) : install(0, NULL, &api);
    if (split && !rc) {
        if (!attached || syncs != 2) abort();
        check_config(argv[3]);
    }
    int out = open_file_host(argv[2], HOST_OUTPUT);
    if (out < 0 || write(out, image, sizeof(image)) != sizeof(image) || close(out)) abort();
    return rc;
}
