/* HDD installation design §6. Run the cdinst machine code extracted from the
 * FD root, answer y then no, and compare the entire disposable IDE medium. */
#include <string.h>
#include "ide_contract.h"
#include "install_apm.h"

static int not_tty(int fd) { return 0; }

extern const u8 boot_pkg[], boot_end[], minimal_pkg[], minimal_end[];
extern int fd_cdinst(int argc, char **argv, KernelAPI *api);
enum { CAPACITY = PM_ROOT_START + 32768 };
static u8 disk[CAPACITY][512], original[sizeof(disk)];
static const char *keys = "1\ny\nno\n";
static int pos[4];
static const u8 *const data[] = {boot_pkg, minimal_pkg};
static u32 size[2];

static void finish(int result)
{
    register int call __asm__("r0") = 1; /* Linux/PPC exit under qemu-user */
    register int code __asm__("r3") = result;
    __asm__ volatile("sc" : : "r"(call), "r"(code) : "memory");
    __builtin_unreachable();
}
static int key(void) { if (!*keys) finish(2); return *keys++; }
static void print(u8 attr, const char *fmt, ...) {}
static int ready(void) { return 1; }
static void puts_serial(const char *s) {}
static int put_serial(u8 ch) { return 0; }
static int mount_cd(const char *p, const char *dev, const char *fs) { return 0; }
static int present(int unit) { return unit == 1; }
static int identify(int unit, void *out)
{
    *(IdeInfo *)out = (IdeInfo){.phys_sector_size = 512, .total_sectors = CAPACITY};
    return unit != 1;
}
static int read_sector(int unit, u32 lba, void *out)
{
    if (unit != 1 || lba >= CAPACITY) finish(2);
    memcpy(out, disk[lba], 512);
    return 0;
}
static int probe(int unit, u32 lba, u32 count, const void *buf)
{
    if (count || unit != 1) finish(2);
    return 0;
}
static int begin(const InstallPlanV1 *p, u32 *handle) { *handle = 1; return 0; }
static int format(int unit, u32 start, u32 sectors)
{
    if (unit != 1 || start != PM_ROOT_START || sectors != CAPACITY-start) finish(2);
    memset(disk[start], 0x55, 512);
    return OS32_ERR_IO;
}
static int end(u32 handle, u32 outcome) { return 0; }
static int mounts(int unit) { return 0; }
static const char *device(const char *p) { return "fd0"; }

static int file(const char *path)
{
    if (!strcmp(path, "/cd0/PPC/BOOT.PKG")) return 0;
    if (!strcmp(path, "/cd0/PPC/MINIMAL.PKG")) return 1;
    return -1;
}
static int stat_file(const char *path, OS32_Stat64 *st, u32 bytes)
{
    if (bytes != sizeof(OS32_Stat64)) return OS32_ERR_INVAL;
    int i = file(path);
    if (i < 0) return OS32_ERR_NOTFOUND;
    *st = (OS32_Stat64){.size = sizeof(OS32_Stat64), .st_mode = OS_S_IFREG, .st_size_lo = size[i]};
    return 0;
}
static int open_file(const char *p, int flags)
{
    int fd = file(p);
    if (fd >= 0) pos[fd] = 0;
    return fd;
}
static int seek_file(int fd, int off, int whence)
{
    if (whence || off < 0 || (u32)off > size[fd]) finish(2);
    return pos[fd] = off;
}
static int read_file(int fd, void *buf, u32 count)
{
    if (count > size[fd]-pos[fd]) count = size[fd]-pos[fd];
    memcpy(buf, data[fd]+pos[fd], count);
    pos[fd] += count;
    return count;
}
static void close_file(int fd) {}

void _start(void)
{
    static KernelAPI api = {.version=KAPI_VERSION, .sys_isatty=not_tty, .kprintf=print, .kbd_trygetchar=key,
        .serial_is_initialized=ready, .serial_putchar=put_serial, .serial_puts=puts_serial,
        .sys_stat64=stat_file, .sys_open=open_file, .sys_close=close_file,
        .sys_read=read_file, .sys_lseek=seek_file, .sys_mount=mount_cd,
        .ide_drive_present=present, .ide_identify=identify, .ide_read_sector=read_sector,
        .ide_write_sectors=probe, .vfs_devname=device, .dev_mount_count=mounts,
        .install_begin_replace=begin, .ext2_format_at=format, .install_end=end};
    size[0] = boot_end-boot_pkg;
    size[1] = minimal_end-minimal_pkg;
    disk[0][510] = 0x55;
    disk[0][511] = 0xaa;
    memcpy(original, disk, sizeof(disk));
    int rc = fd_cdinst(0, 0, &api);
    if (memcmp(original, disk, sizeof(disk))) finish(3);
    finish(rc || *keys);
}
