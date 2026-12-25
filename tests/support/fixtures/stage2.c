/* Run the actual installer entry against a disposable sector image and files. */
#include "ls.h"
#include "install_replace/host.h"
#include "ide_contract.h"
#include "userland/system/inst_hdd.h"

KernelAPI *kapi;
static int not_tty(int fd) { return 0; }

int install(int argc, char **argv, KernelAPI *api);
int os32_ls(const char *path, DirCallback cb, void *ctx) { abort(); }

static const char *fault;
static int hdd, disk, writes, confirmed, authorized, rereads, flushed;
static int is(const char *s) { return !strcmp(fault, s); }

static void capture(u8 attr, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    print_args(fmt, args);
    va_end(args);
}

static int key(void)
{
    if (hdd) abort();
    confirmed = !is("cancel");
    return confirmed ? 'y' : 'n';
}

static void init(void) { if (hdd) abort(); }
static int root_lba(u32 *out)
{
    if (!hdd) abort();
    *out = is("overlap") ? 17 : is("stale") ? 18 : 1632;
    return is("unmounted") ? OS32_ERR_NOMOUNT : 0;
}
static int present(int drive) { return drive == 0; }
static int identify(int drive, void *buf)
{
    IdeInfo *info = buf;
    if (drive) abort();
    *info = (IdeInfo){.phys_sector_size = is("sasi") ? 256 : 512,
                      .total_sectors = is("capacity") ? 4097 : 4096};
    kstrcpy(info->serial, is("blank") ? "" : is("serial") ? "ATA-2" : "ATA-1");
    return 0;
}

static int cached_info(int drive, void *buf)
{
    if (drive || !hdd) abort();
    /* Same cylinder size, different LBA for C/H/S 0/1/0. */
    *(IdeInfo *)buf = (IdeInfo){.heads = 4, .sectors = 34};
    return is("no-ata") ? -1 : 0;
}

static int geometry(int drive, HddGeom *hg)
{
    if (drive) abort();
    *hg = (HddGeom){.bios_queried = !is("unqueried"), .bios_valid = !is("invalid") && !is("no-ata"),
                    .bios_cyl = 30, .bios_heads = 8, .bios_spt = 17,
                    .bios_seclen = 512, .bios_da = 0x80};
    return is("unmeasured") ? -1 : 0;
}

static int probe(int drive, u32 lba, u32 count, const void *p)
{
    if (drive || lba || count || p) abort();
    authorized = !is("denied");
    return authorized ? 0 : -1;
}

static int read_sector(int drive, u32 lba, void *p)
{
    if (hdd && (lba < 1 || lba > 17)) abort();
    if (lba == 1 && is("table-read")) return -1;
    if (drive || lba >= 4096 || lseek(disk, lba*512, 0) < 0 || read(disk, p, 512) != 512)
        abort();
    if (!writes && lba == 5 && is("read")) return -1;
    if (writes) {
        if (rereads >= 16 && (!flushed || is("flush") || is("identify") ||
                              lba != 2 + rereads - 16)) abort();
        rereads++;
        if ((is("sector") && rereads == 4) ||
            ((is("final") || is("unsupported-final")) && rereads == 32))
            ((u8 *)p)[511] ^= 1;
    }
    return 0;
}

static int write_sector(int drive, u32 lba, const void *p)
{
    if (!authorized || !confirmed || drive || lba < 2 || lba > 17 || lba != 2 + writes ||
        rereads != writes) abort();
    if (is("partial") && lba == 6) return -1;
    if (lseek(disk, lba*512, 0) < 0 || write(disk, p, 512) != 512) abort();
    writes++;
    return 0;
}

static int flush(int drive)
{
    if (drive || !authorized || !confirmed || writes != 16 || rereads != 16 || flushed)
        abort();
    flushed = 1;
    if (is("identify")) return IDE_ERR_IDENTIFY;
    if (is("unsupported") || is("unsupported-final")) return IDE_ERR_NO_FLUSH;
    return is("flush") ? -1 : 0;
}

static const char *devname(const char *path)
{
    if (!strcmp(path, "/")) {
        if (is("hd1")) return "hd1";
        return (hdd && !is("fd")) || is("hdd") ? "hd0" : "fd0";
    }
    if (is("absent")) return "";
    if (strcmp(path, "/host")) abort();
    return is("local") ? "hd0" : is("lan") ? "LAN" : "hostdrv";
}

static int stat_file(const char *path, OS32_Stat64 *st, u32 len)
{
    if (len != sizeof(*st)) return OS32_ERR_INVAL;
    int size = file_size(path+1);
    if (size < 0) return OS32_ERR_NOTFOUND;
    if (is("grew") && !strcmp(path, "/host/new.bin")) size--;
    *st = (OS32_Stat64){.size=sizeof(*st), .st_mode=OS_S_IFREG, .st_size_lo=size};
    return 0;
}

static int open_file(const char *path, int mode)
{
    if (!mode) return open_file_host(path+1, HOST_RDONLY);
    if (strcmp(path, "/host/stage2.bin") && strcmp(path, "/host/stage2.id")) abort();
    return is("readonly") ? -1 : open_file_host(path+1, HOST_OUTPUT);
}

static int save(int fd, const void *p, u32 n)
{
    return write(fd, p, is("short") ? n-1 : n);
}

static int load(int fd, void *p, u32 n)
{
    int got = read(fd, p, is("short-image") ? n-1 : n);
    if ((is("corrupt") && got == 8192) || (is("bad-id") && got == 32)) ((u8 *)p)[0] ^= 1;
    return got;
}

static void close_file(int fd) { if (close(fd)) abort(); }

int main(int argc, char **argv)
{
    KernelAPI api = {.sys_isatty=not_tty, .kprintf=capture, .kbd_trygetchar=key, .vfs_devname=devname,
        .hdd_geom_info=geometry, .ide_init=init, .ide_drive_present=present, .ide_identify=identify,
        .ide_read_sector=read_sector, .ide_write_sector=write_sector, .ide_write_sectors=probe,
        .ide_flush=flush, .hd0_root_lba=root_lba, .ide_get_info=cached_info, .sys_lseek=lseek,
        .sys_stat64=stat_file, .sys_open=open_file, .sys_read=load, .sys_write=save,
        .sys_close=close_file};
    fault = argv[1];
    hdd = !strncmp(fault, "hdd-", 4);
    if (hdd) {
        fault += 4;
        confirmed = !is("preview");
    }
    disk = open_file_host("disk", 2);
    if (disk < 0) abort();
    int rc = install(argc-2, argv+2, &api);
    if (is("preview")) {
        if (rc || writes || flushed) abort();
    } else if (!rc && (writes != 16 || rereads != 32 || !flushed)) abort();
    if ((is("flush") || is("identify")) && (!flushed || rereads != 16)) abort();
    if (is("unsupported-final") && rereads != 32) abort();
    if (close(disk)) abort();
    return rc;
}
