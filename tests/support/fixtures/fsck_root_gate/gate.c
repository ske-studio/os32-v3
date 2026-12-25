#include "ext2_priv.h"
#include "boot_fsck.h"
#include "config.h"
#include "platform_ext2.h"
#include "install_access.h"
#include "vfs_device.h"
#include "../fail.h"

static Device disk;
static Ext2Ctx mount_ctx = {.mounted = 1, .dev = &disk, .base_lba = 7, .part_len = 9};
static int fat_ctx;
static u32 last_write;
static int busy, allowed = 1, writes, resolves;
static char buf[512];
static u8 sb[512];
static int runs, reboots, result, modify;
static const char *expected;

void kprintf(u8 attr, const char *fmt, ...) {}
static int keys;
int input_trygetkey(void)
{
    /* Two buffered keys, an empty queue, then a new key. */
    keys++;
    return keys <= 2 || keys == 4 ? 1 : -1;
}
int sys_time_now(u32 *lo, u32 *hi) { *lo = keys > 4 ? 30000000u : 0; *hi = 0; return 0; }
void sys_reboot(void) { reboots++; }
int exec_last_result(int *kind, int *code)
{
    *kind = EXEC_KIND_EXITED;
    *code = result;
    return 0;
}

int exec_run_shell(const char *cmd, int line_edit)
{
    u32 n;
    runs++;
    keys = 0;
    FAIL_IF(le16_rd(sb + 52) || le16_rd(sb + 54) != 0xffff,
            "request still set when fsck starts");
    FAIL_IF(line_edit || kstrcmp(cmd, expected), "boot shell arguments");
    FAIL_IF(ext2_raw_open("hd0", 1, &n) != 3, "root window closed");
    if (modify) {
        FAIL_IF(ext2_raw_io(1, 0, 1, buf) || !mount_ctx.raw_written ||
                ext2_check_writable(&mount_ctx) != EXT2_ERR_ROFS, "root write protection");
    }
    return 0;
}

int exec_disk_write_allowed(void) { return allowed; }
int vfs_fd_mount_busy(void *ctx, int pinned) { return ctx == &mount_ctx && !pinned && busy; }
void vfs_fd_invalidate_mount(void *ctx) {}
void console_printf(u8 attr, const char *fmt, ...) {}
Device *dev_find(const char *name) { return 0; }

#if defined(__PPC__)
const struct install_medium *platform_install_medium(void) { return 0; }
int install_admit(struct install_access *access, u32 unit, enum install_op op,
                  u32 lba, u32 count, const void *bytes) { __builtin_trap(); }
void install_complete(struct install_access *access) { __builtin_trap(); }
int install_mount_visible(u32 unit) { __builtin_trap(); }
int install_mount_lock(const struct install_access *access, unsigned *flags) { __builtin_trap(); }
void install_mount_unlock(unsigned flags) { __builtin_trap(); }

u32 platform_ext2_physical(int drive, u32 base)
{
    return VFS_HD_PART(drive) ? base : 11 + base;
}
#endif

static void *mount_ext2(int drive) { return &mount_ctx; }
static void *mount_fat(int drive) { return &fat_ctx; }
static void unmount_fs(void *ctx) {}

static void ext2_range(void *ctx, u32 *start, u32 *count)
{
    *start = 7;
    *count = 9;
}

static void fat_range(void *ctx, u32 *start, u32 *count)
{
    *start = 32;
    *count = 9;
}

int platform_ext2_resolve(int drive, Device **dev, u32 *base, u32 *len)
{
    resolves++;
    if (drive == OS32_DRV_LOOP(0)) return EXT2_ERR_INVAL;
    *dev = &disk;
    *base = drive == OS32_DRV_HDPART(0, 2) ? 64 : 11;
#if defined(__PPC__)
    if (drive == 0) *base = 0;
#endif
    *len = 9;
    return 0;
}

int dev_blk_read_lba(Device *dev, u32 sector, int count, void *p)
{
    if (dev == &disk && sector == 9 && count == 1) {
        kmemcpy(p, sb, 512);
        return 0;
    }
    return dev == &disk && sector == 7 && count == 1 && p == buf ? 0 : -1;
}

int dev_blk_write_lba(Device *dev, u32 sector, int count, const void *p)
{
    if (dev == &disk && sector == 9 && count == 1) {
        kmemcpy(sb, p, 512);
        return 0;
    }
    if (dev != &disk || count != 1 || p != buf) return -1;
    last_write = sector;
    writes++;
    return 0;
}

int probe(void)
{
    static const struct vfs_device_name names[] = {
        {"hd", VFS_NAME_DIGIT_PREFIX, VFS_DEV_HD, 0, 2},
        {"lo", VFS_NAME_DIGIT_EXACT, VFS_DEV_LOOP, 0, 1},
    };
    static VfsOps ext2 = {.name = "ext2", .mount = mount_ext2,
                         .umount = unmount_fs, .part_range = ext2_range};
    static VfsOps fat = {.name = "fat", .mount = mount_fat,
                        .umount = unmount_fs, .part_range = fat_range};
    u32 n;
    vfs_device_names_register(names, sizeof(names) / sizeof(names[0]));
    FAIL_IF(vfs_register_fs(&ext2) || vfs_register_fs(&fat) ||
            vfs_mount("/mnt", "hd0", "fat") || vfs_mount("/m", "hd0", "ext2") ||
            vfs_mount("/loop", "lo0", "fat"), "mount setup");
    FAIL_IF(ext2_raw_open("hd0", 1, &n) != 1 || n != 9 || resolves, "mounted lookup");
    FAIL_IF(ext2_raw_io(0, 0, 1, buf), "mounted read");
    FAIL_IF(!ext2_raw_io(1, 0, 1, buf) || writes, "mounted device accepted write");
    busy = 1;
    FAIL_IF(ext2_raw_open("/m/", 1, &n) != VFS_ERR_BUSY, "busy mount");
    busy = 0;
    FAIL_IF(ext2_raw_open("/m/", 0, &n) != 1 || ext2_raw_io(0, 0, 1, buf), "mount with trailing slash");
    FAIL_IF(ext2_raw_open("/mnt", 1, &n) != OS32_EXT2_NOT_EXT2 ||
            ext2_raw_open("lo0", 1, &n) != OS32_EXT2_NOT_EXT2 || resolves, "mounted FAT");
    FAIL_IF(vfs_umount_checked("/loop") ||
            ext2_raw_open("lo0", 0, &n) != VFS_ERR_INVAL, "unmounted non-ext2 loop");
    FAIL_IF(vfs_umount_checked("/m") || vfs_mount("/part", "hd0p1", "ext2"), "mount numbered partition");
    FAIL_IF(ext2_raw_open("hd0", 1, &n) != VFS_ERR_BUSY ||
            !ext2_raw_io(1, 0, 1, buf), "overlapping mounted partition");
    allowed = 0;
    FAIL_IF(ext2_raw_open("hd0p2", 1, &n) != OS32_ERR_NOSYS, "console required");
    allowed = 1;
    FAIL_IF(ext2_raw_open("hd0p2", 1, &n) || n != 9, "open adjacent partition");
    FAIL_IF(!ext2_raw_io(1, 8, 2, buf) || !ext2_raw_io(1, ~0u, 1, buf), "partition range");
    FAIL_IF(ext2_raw_io(1, 8, 1, buf) || writes != 1 || last_write != 72, "unmounted write");
    FAIL_IF(ext2_raw_open("hd0p2", 0, &n) || !ext2_raw_io(1, 8, 1, buf), "read only");
    ext2_raw_reset();
    FAIL_IF(!ext2_raw_io(0, 0, 1, buf), "stale medium");
    FAIL_IF(vfs_umount_checked("/part") || vfs_mount("/", "hd0", "ext2"), "mount root");
    busy = 1;
    FAIL_IF(ext2_raw_open("/", 1, &n) != 2 || !ext2_raw_io(1, 0, 1, buf) ||
            !ext2_check_request("hd0", 3), "root protection");
    FAIL_IF(ext2_raw_open("/", 0, &n) != 2 || ext2_raw_io(0, 0, 1, buf), "root with FAT on same disk");
    FAIL_IF(ext2_raw_open("hd0p1", 0, &n) != 2 || ext2_raw_io(0, 0, 1, buf),
            "numbered root read");
    static const u16 cases[][3] = {
        {0xffff, 0xffff, 0}, {0, 5, 0}, {3, 4, 0}, {1, 0, 0}, {2, 1, 0},
        {1, 1, 1}, {2, 3, 2}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        le16_wr(sb + 54, cases[i][0]);
        le16_wr(sb + 52, cases[i][1]);
        FAIL_IF(ext2_check_mode(sb) != cases[i][2], "mount count selection");
    }
    sb[58] = 3;
    boot_root_check();
    FAIL_IF(runs || reboots, "unexpected boot check");
    expected = SYS_SHELL_BIN " --fsck -p hd0";
    FAIL_IF(ext2_check_request("hd0p1", 1) || !boot_root_pending() ||
            le16_rd(sb + 52) != 1 || le16_rd(sb + 54) != 1, "schedule preen");
    result = 8;
    boot_root_check();
    FAIL_IF(runs != 1 || keys != 4 || reboots || boot_root_pending() || mount_ctx.raw_written ||
            !ext2_raw_io(1, 0, 1, buf), "read only boot check");
    expected = SYS_SHELL_BIN " --fsck -y hd0";
    FAIL_IF(ext2_check_request("hd0", 2) || le16_rd(sb + 52) != 2 ||
            le16_rd(sb + 54) != 2, "schedule repair");
    modify = 1;
    result = 130;
    boot_root_check();
    FAIL_IF(runs != 2 || keys != 4 || reboots != 1 || mount_ctx.check_window || sb[58] != 3,
            "interrupted repair restart");
    return 0;
}
