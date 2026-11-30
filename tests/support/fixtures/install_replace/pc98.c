/* HDD installation design §6 P1-1. Run install's normal entry with the same
 * raw image, keys and installation files for the baseline and candidate. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ls.h"
#include "ide_contract.h"
#include "userland/system/inst_hdd.h"

enum { SECTORS = 40960, FILE_BYTES = 512 };
static u8 image[SECTORS][512];
static const char *scenario, *keys;
static int source_read, mounted, shell_copied, writing_shell;
static FILE *package;
int cdinst(int argc, char **argv, KernelAPI *api);
void dbg_serial_init(KernelAPI *api) {}
void dbg_serial_puts(const char *s) {}
void dbg_serial_printf(const char *fmt, ...) {}
int install(int argc, char **argv, KernelAPI *api);

static void capture(u8 attr, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("[%02x]", attr);
    vprintf(fmt, ap);
    va_end(ap);
}
static int key(void) { if (!*keys) abort(); return *keys++; }
static int present(int unit) { return unit == 0 && strcmp(scenario, "absent"); }
static int identify(int unit, void *buf)
{
    IdeInfo *info = buf;
    strcpy(info->model, "Fixture");
    info->size_mb = SECTORS / 2048;
    info->total_sectors = SECTORS;
    return !strcmp(scenario, "identify");
}
static int geom(int unit, HddGeom *g)
{
    *g = (HddGeom){.ata_present=1, .ata_total=SECTORS, .addr_mode=HDPREP_AMODE_LBA28,
        .bios_queried=1, .bios_valid=1, .bios_cyl=640, .bios_heads=4,
        .bios_spt=16, .bios_seclen=512};
    return 0;
}
static int read_sector(int unit, u32 lba, void *buf)
{
    if (unit || lba >= SECTORS) abort();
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
    memset(image[lba], 0xfa, 512);
    return 0;
}
static int stat_file(const char *path, OS32_Stat *st)
{
    if (!strcmp(scenario, "absent") || !strcmp(scenario, "identify")) abort();
    if (!strcmp(scenario, "media")) return -1;
    if (!strncmp(path, "/cd0/", 5)) {
        FILE *f = fopen(path+1, "rb");
        if (!f) return -1;
        fseek(f, 0, SEEK_END);
        *st = (OS32_Stat){.st_mode=OS_S_IFREG, .st_size=ftell(f)};
        fclose(f);
        return 0;
    }
    if (!strcmp(path, "/hd0/sys/shell.bin") && !shell_copied) return -1;
    *st = (OS32_Stat){.st_mode=OS_S_IFREG, .st_size=FILE_BYTES};
    return 0;
}
int os32_ls(const char *path, DirCallback cb, void *ctx)
{
    if (!strcmp(path, "/sys")) {
        DirEntry_Ext file = {0};
        strcpy(file.name, "shell.bin");
        file.size = FILE_BYTES;
        cb(&file, ctx);
    }
    return 0;
}
static int open_file(const char *path, int mode)
{
    if (!strncmp(path, "/cd0/", 5)) {
        package = fopen(path+1, "rb");
        return package ? 3 : -1;
    }
    if (mode == KAPI_O_RDONLY) { source_read = 0; return 1; }
    writing_shell = !strcmp(path, "/hd0/sys/shell.bin");
    return 2;
}
static int read_file(int fd, void *buf, u32 n)
{
    if (fd == 3) return fread(buf, 1, n, package);
    if (fd != 1 || n < FILE_BYTES) abort();
    if (source_read) return 0;
    memset(buf, 0xab, FILE_BYTES);
    source_read = 1;
    return FILE_BYTES;
}
static int write_file(int fd, const void *buf, u32 n)
{
    if (fd != 2) abort();
    if (writing_shell) shell_copied = 1;
    return n;
}
static int mount_disk(const char *path, const char *dev, const char *fs) { if (!strcmp(path, "/hd0")) mounted = 1; return 0; }
static const char *devname(const char *path) { return !strcmp(path, "/") ? "fd0" : "hd0"; }
static int mount_count(int unit) { return mounted; }
static int is_mounted(const char *path) { return mounted; }
static int mkdir_ok(const char *path) { return 0; }
static int sync_ok(void) { return 0; }
static void init(void) {}
static void close_file(int fd) { if (fd == 3) fclose(package); }
static int seek_file(int fd, int pos, int whence) { return fseek(package, pos, whence) ? -1 : ftell(package); }
static void *allocate(u32 n) { return malloc(n); }

int main(int argc, char **argv)
{
    if (argc < 3 || argc > 4) return 2;
    scenario = argv[1];
    keys = !strcmp(scenario, "cancel") ? "n" :
           !strcmp(scenario, "erase") ? "y\nno\n" : "y\nERASE\n";
    if (argc == 4) keys = !strcmp(scenario, "cancel") ? "1\nn" : "1\ny\nno\n";
    image[0][510] = 0x55;
    image[0][511] = 0xaa;
    KernelAPI api = {.version=KAPI_VERSION, .sys_lseek=seek_file, .kprintf=capture, .kbd_trygetchar=key, .mem_alloc=allocate,
        .mem_free=free, .ide_init=init, .ide_drive_present=present, .ide_identify=identify,
        .ide_read_sector=read_sector, .ide_write_sector=write_sector, .ide_write_sectors=probe,
        .hdd_geom_info=geom, .ext2_format_at=format, .sys_stat=stat_file, .sys_open=open_file,
        .sys_read=read_file, .sys_write=write_file, .sys_close=close_file, .sys_mount=mount_disk,
        .vfs_devname=devname, .dev_mount_count=mount_count, .sys_is_mounted=is_mounted,
        .sys_mkdir=mkdir_ok, .vfs_sync=sync_ok};
    int rc = argc == 4 ? cdinst(0, NULL, &api) : install(0, NULL, &api);
    FILE *out = fopen(argv[2], "wb");
    if (!out || fwrite(image, sizeof(image), 1, out) != 1 || fclose(out)) abort();
    return rc;
}
