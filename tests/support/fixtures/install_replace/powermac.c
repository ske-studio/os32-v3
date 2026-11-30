/* HDD installation design §3, §6. Invoke install and cdinst with the same
 * writable raw disk. Stop on the first format write, after observing begin. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#undef st_atime
#undef st_mtime
#undef st_ctime
#include "ls.h"
#include "ide_contract.h"
#include "install_apm.h"
#include "lib/crc32_core.inc"
enum { CAPACITY = PM_ROOT_START + 32768 };
static u8 disk[CAPACITY][512], original[sizeof(disk)];
static int read_error, ordinary, replace, writes;
static const char *keys;
int install(int argc, char **argv, KernelAPI *api);
int cdinst(int argc, char **argv, KernelAPI *api);
void dbg_serial_init(KernelAPI *api) {}
void dbg_serial_puts(const char *s) {}
void dbg_serial_printf(const char *fmt, ...) {}
static void capture(u8 attr, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}
static int key(void) { if (!*keys) abort(); return *keys++; }
static int present(int unit) { return unit == 0; }
static int identify(int unit, void *buf)
{
    *(IdeInfo *)buf = (IdeInfo){.phys_sector_size=512, .total_sectors=CAPACITY};
    return unit;
}
static int read_sector(int unit, u32 lba, void *buf)
{
    if (unit || lba >= CAPACITY || (read_error && lba == 37)) return OS32_ERR_IO;
    memcpy(buf, disk[lba], 512);
    return 0;
}
static int probe(int unit, u32 lba, u32 n, const void *bytes)
{
    if (unit || lba || n || bytes) abort();
    return 0;
}
static int begin(const InstallPlanV1 *p, u32 *h)
{
    ++ordinary;
    *h = 1;
    return 0;
}
static int begin_replace(const InstallPlanV1 *p, u32 *h)
{
    if (p->original_table_sectors != 4 || p->raw_unit || p->capacity != CAPACITY ||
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
    if (unit || start != PM_ROOT_START || n != CAPACITY-start) abort();
    ++writes;
    disk[start][0] ^= 0xdb;
    return OS32_ERR_IO;
}
static int end(u32 h, u32 outcome) { return 0; }
static int count(int unit) { return 0; }
static const char *devname(const char *path) { return "fd0"; }
static int mount_disk(const char *p, const char *d, const char *fs) { return 0; }
static int stat_file(const char *p, OS32_Stat *s)
{
    struct stat st;
    if (stat(p+1, &st)) return OS32_ERR_NOTFOUND;
    *s = (OS32_Stat){.st_mode=OS_S_IFREG, .st_size=st.st_size};
    return 0;
}
static int open_file(const char *p, int mode) { return open(p+1, O_RDONLY); }
static int read_file(int fd, void *buf, u32 n) { return read(fd,buf,n); }
static int seek_file(int fd, int pos, int whence) { return lseek(fd,pos,whence); }
static void close_file(int fd) { close(fd); }
static void *allocate(u32 n) { return malloc(n); }
int os32_ls(const char *path, DirCallback cb, void *ctx) { return 0; }
int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    int cd = !strcmp(argv[1],"cdinst");
    int foreign = !strcmp(argv[2],"foreign"), residue = !strcmp(argv[2],"residue");
    read_error = !strcmp(argv[2],"io");
    int approve = !strcmp(argv[3],"approve"), cancel = !strcmp(argv[3],"cancel");
    if (foreign) {
        pm_apm_header(disk[0], CAPACITY);
        memcpy(disk[1], "PM", 2);
        pm_put_word(disk[1]+4, 1);
    } else if (residue) disk[37][71] = 0x53;
    memcpy(original,disk,sizeof(disk));
    keys = cd ? (cancel ? "1\nn" : approve ? "1\ny\nERASE\n" : "1\ny\nno\n")
              : (cancel ? "n" : approve ? "y\nERASE\n" : "y\nno\n");
    KernelAPI api = {.version=KAPI_VERSION, .kprintf=capture, .kbd_trygetchar=key,
        .mem_alloc=allocate, .mem_free=free, .ide_identify=identify, .ide_drive_present=present,
        .ide_read_sector=read_sector, .ide_write_sectors=probe, .dev_mount_count=count,
        .vfs_devname=devname, .sys_mount=mount_disk, .sys_stat=stat_file,
        .sys_open=open_file, .sys_read=read_file, .sys_lseek=seek_file, .sys_close=close_file,
        .install_begin=begin, .install_begin_replace=begin_replace, .ext2_format_at=format, .install_end=end};
    int rc = cd ? cdinst(0,NULL,&api) : install(0,NULL,&api);
    if (!approve || read_error) {
        if (memcmp(disk,original,sizeof(disk)) || ordinary || replace || writes) return 3;
        return rc != !!read_error;
    }
    return rc != 1 || writes != 1 || replace != (foreign || residue) ||
           ordinary != !(foreign || residue);
}
