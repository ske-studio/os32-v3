#include "fail.h"
#include "dev.h"
#include "install_access.h"
#include "kstring.h"
#include "ls.h"
#include "os32api.h"
#include "vfs_device.h"

int main(int argc, char **argv, KernelAPI *api);

static int fd_context, hd_context;
static int allocations, syncs;
static const char *checked_device;

/* Stop hsync immediately after the FD guard. Observe its real KAPI lookup. */
static void *stop_after_guard(u32 size)
{
    allocations++;
    return 0;
}

static const char *device_name(const char *path)
{
    const char *dev = vfs_devname(path);
    if (*dev) checked_device = dev;
    return dev;
}

void kprintf(u8 attr, const char *fmt, ...) {}
void console_printf(u8 attr, const char *fmt, ...) {}
int os32_ls(const char *path, DirCallback cb, void *ctx) { __builtin_trap(); }

int vfs_fd_mount_busy(void *ctx, int pinned_only) { return 0; }
void vfs_fd_invalidate_mount(void *ctx) {}
void vfs_fd_stale_mount(void *ctx) { __builtin_trap(); }
Device *dev_find(const char *name) { __builtin_trap(); }

static void *mount_fs(int encoded)
{
    return VFS_MOUNT_DEV_TYPE(encoded) == VFS_DEV_HD ? &hd_context : &fd_context;
}

static void *mount_fat(int encoded)
{
    return VFS_MOUNT_DEV_TYPE(encoded) == VFS_DEV_FD ? &fd_context : 0;
}

static void *mount_usb(int encoded)
{
    return VFS_MOUNT_DEV_TYPE(encoded) == VFS_DEV_USB ? &hd_context : 0;
}

static void unmount_fs(void *ctx) {}

static int is_mounted(void *ctx) { return ctx == &hd_context; }

static int sync_fs(void *ctx)
{
    syncs++;
    return VFS_OK;
}

static int mkdir_fs(void *ctx, const char *path)
{
    if (ctx == &hd_context && !kstrcmp(path, "/child")) {
        hd_context++;
        return VFS_OK;
    }
    if (ctx == &fd_context) fd_context++;
    return VFS_ERR_IO;
}

#if defined(__PPC__)
static int view_unit(unsigned logical, u32 *unit)
{
    if (logical != 0) return 0;
    *unit = 1;
    return 1;
}

const struct install_medium *platform_install_medium(void)
{
    static const struct install_medium medium = {.view_unit = view_unit};
    return &medium;
}

int install_admit(struct install_access *access, u32 unit, enum install_op op,
                  u32 lba, u32 count, const void *bytes)
{
    if (unit != 1 || op != INSTALL_MOUNT) __builtin_trap();
    *access = (struct install_access){0};
    return VFS_OK;
}

void install_complete(struct install_access *access) {}
int install_mount_visible(u32 unit) { return unit == 1; }
int install_mount_lock(const struct install_access *access, unsigned *flags) { __builtin_trap(); }
void install_mount_unlock(unsigned flags) { __builtin_trap(); }
#endif

static int real, rows, failed;
static const char *expected;

static int list(void *ctx, const char *path, vfs_dir_cb cb, void *arg, int (*stop)(void))
{
    if (failed) return VFS_ERR_IO;
    if (real) {
        VfsDirEntry e = { .name = "hd0", .type = VFS_TYPE_DIR };
        cb(&e, arg);
    }
    return 0;
}

static int lookup(void *ctx, const char *path, OS32_Stat *st)
{
    if (ctx != &fd_context) __builtin_trap();
    return real && !kstrcmp(path, "/hd0") ? 0 : VFS_ERR_NOTFOUND;
}

static void count(const VfsDirEntry *e, void *arg)
{
    if (e->type != VFS_TYPE_DIR || e->size || kstrcmp(e->name, expected)) rows += 10;
    rows++;
}

static int listing(const char *path, int skip, const char *name)
{
    rows = 0;
    expected = name;
    return vfs_ls_window(path, skip, 1, count, 0, 0) || rows != !!*name;
}

int probe(void)
{
    static const struct vfs_device_name names[] = {
        {"fd0", VFS_NAME_EXACT, VFS_DEV_FD, 0, 1},
        {"ud", VFS_NAME_DIGIT_EXACT, VFS_DEV_USB, 0, 2},
        {"fd1", VFS_NAME_EXACT, VFS_DEV_FD, 1, 1},
        {"hd0", VFS_NAME_EXACT, VFS_DEV_HD, 0, 1},
    };
    static VfsOps fs = {.name = "ext2", .mount = mount_fs, .umount = unmount_fs,
                        .is_mounted = is_mounted, .sync = sync_fs, .mkdir = mkdir_fs};
    static VfsOps usb = {.name = "fat", .mount = mount_usb, .umount = unmount_fs,
                         .is_mounted = is_mounted};
    static VfsOps fat = {.name = "fat", .mount = mount_fat, .umount = unmount_fs,
                         .is_mounted = is_mounted, .sync = sync_fs, .mkdir = mkdir_fs};
    static KernelAPI api = {.version = KAPI_VERSION, .kprintf = kprintf,
                            .mem_alloc = stop_after_guard, .vfs_devname = device_name};
    char *argv[] = {"hsync", "hd0", 0};

    vfs_device_names_register(names, sizeof(names) / sizeof(names[0]));
    if (vfs_register_fs(&fat) || vfs_register_fs(&fs)) return 1;
#if defined(__PPC__)
    if (vfs_mount("//", "hd0", "ext2") || vfs_install_precheck(0) ||
        vfs_install_precheck(1) != VFS_ERR_BUSY || syncs) return 4;
    vfs_umount("//");
#endif
    if (vfs_mount("/", "fd0", "fat") || vfs_mount("/hd0/", "hd0", "ext2")) return 1;
    if (main(2, argv, &api) != 1 || allocations != 1 ||
        !checked_device || kstrcmp(checked_device, "hd0") ||
        vfs_mkdir("/hd0//child/") || hd_context != 1 || fd_context ||
        vfs_mkdir("/hd0") != VFS_ERR_EXIST) return 2;

    if (*vfs_devname("/hd00") || vfs_umount_checked("/hd00") != VFS_ERR_NOTFOUND ||
        syncs) return 3;
    argv[1] = "hd00";
    checked_device = 0;
    if (main(2, argv, &api) != 1 || allocations != 1 ||
        !checked_device || kstrcmp(checked_device, "fd0")) return 3;
    vfs_umount("/hd00");
    if (vfs_is_mounted("/hd00") || *vfs_fstype("/hd00") ||
        !vfs_is_mounted("/hd0") || kstrcmp(vfs_fstype("/hd0"), "ext2")) return 3;
    fat.list_dir = list;
    fat.stat = lookup;
    if (listing("/", 0, "hd0") || listing("/", 1, "")) return 5;
    real = 1;
    if (listing("/", 0, "hd0") || listing("/", 1, "")) return 6;
    if (vfs_mount("/hd00", "fd1", "fat") || listing("/", 1, "hd00") ||
        listing("/", 2, "")) return 9;
    vfs_umount("/hd00");
    real = 0;
    failed = 1;
    rows = 0;
    if (vfs_ls("/", count, 0, 0) != VFS_ERR_IO || rows) return 7;
    failed = 0;
    vfs_umount("/hd0");
    if (*vfs_devname("/hd0/")) return 3;
    if (vfs_mount("/hd0/", "hd0", "ext2") || vfs_umount_checked("/hd0") ||
        syncs != 1 || *vfs_devname("/hd0/")) return 3;
    if (vfs_mount("/a/b", "hd0", "ext2") || listing("/", 0, "") ||
        listing("/a", 0, "b") || listing("/hd00", 0, "")) return 8;

    FAIL_IF(vfs_register_fs(&usb), "second fat registration");
    FAIL_IF(vfs_register_fs(&usb) != VFS_ERR_EXIST, "duplicate fat ops");
    FAIL_IF(vfs_mount("/u", "ud0", "fat") || !vfs_is_mounted("/u"),
            "second fat backend not tried");
    FAIL_IF(vfs_mount("/v", "ud0", "fat") != VFS_ERR_EXIST, "duplicate fat mount");
    FAIL_IF(vfs_mount("/v", "hd0", "fat") != VFS_ERR_IO, "both fat backends declined");
    return 0;
}
