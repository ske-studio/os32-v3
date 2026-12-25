#include "fail.h"
#include "dev.h"
#include "install_access.h"
#include "kstring.h"
#include "ls.h"
#include "os32api.h"
#include "vfs_device.h"

#include "userland/system/hsync.c"
void os32_yield_tick(void) {}
#include "sys/kern/init/boot_usr.c"

void vfs_fd_invalidate_ino(void *ctx, u32 ino) {}
int vfs_fd_rename_busy(void *ctx, const char *a, const char *b) { return 0; }
int vfs_fd_pinned_busy(void *ctx, int has, u32 ino, const char *p) { return 0; }

static const char *configured = "hd1p1";

int bootcfg_get_path(const char *path, const char *key, char *out, unsigned cap)
{
    FAIL_IF(kstrcmp(path, SYS_SYSTEM_CFG), "boot config path");
    kstrncpy(out, !kstrcmp(key, "USRDEV") ? configured : "0", cap);
    return 1;
}

int bootcfg_get(const char *key, char *out, unsigned cap)
{
    return bootcfg_get_path(SYS_SYSTEM_CFG, key, out, cap);
}

static int bind_usr(const char *prefix, int root, const char *dev)
{
    return root == 4 && !kstrncmp(prefix, "/hd0", 4) && !kstrcmp(dev, "hd0");
}

static int directory(void *ctx, const char *path, VfsStat *st)
{
    st->st_mode = OS_S_IFDIR;
    return 0;
}

static int move(void *ctx, const char *a, const char *b)
{
    return kstrcmp(a, "/usr/a") || kstrcmp(b, "/data/a");
}

static int cfg_open(const char *path, int mode)
{
    FAIL_IF(kstrcmp(path, "/hd0/etc/system.cfg"), "usr config path");
    return 1;
}
static int cfg_read(int fd, void *buf, u32 size)
{
    const char json[] = "{\"USRDEV\":\"hd0\"}";
    if (size != FILE_BUF_SIZE) return 0;
    kmemcpy(buf, json, sizeof(json)-1);
    return sizeof(json)-1;
}
static void cfg_close(int fd) {}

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
Device *dev_find(const char *name)
{
    static Device usb = {.name = "ud0", .type = DEV_BLOCK, .bus_type = DEV_BUS_USB};
    return !kstrcmp(name, usb.name) ? &usb : 0;
}

static int hd1_start[] = {100, 100, 200};

static void part_range(void *ctx, u32 *start, u32 *sectors)
{
    *start = ctx == &hd_context ? 0 : *(int *)ctx;
    *sectors = 100;
}

static void *mount_fs(int encoded)
{
    int id = VFS_MOUNT_DEV_ID(encoded);
    if (VFS_MOUNT_DEV_TYPE(encoded) == VFS_DEV_HD && VFS_HD_UNIT(id) == 1)
        return &hd1_start[VFS_HD_PART(id)];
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
    if (ctx == &fd_context && !kstrcmp(path, "/written")) return VFS_OK;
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
        if (real == 2) kstrncpy(e.name, "db", sizeof(e.name));
        cb(&e, arg);
    }
    return 0;
}

static int lookup(void *ctx, const char *path, VfsStat *st)
{
    if (ctx != &fd_context) __builtin_trap();
    if (real == 2 && !kstrcmp(path, "/hd0/db")) return 0;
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

static void count_entry(const VfsDirEntry *entry, void *arg)
{
    const char *const *names = arg;
    FAIL_IF(rows >= 5 || kstrcmp(entry->name, names[rows]), "usr listing");
    rows++;
}

static void split_test(KernelAPI *calls, VfsOps *fs)
{
    char rel[VFS_MAX_PATH];
    static u8 buffer[FILE_BUF_SIZE];
    api = calls;
    api->sys_open = cfg_open;
    api->sys_read = cfg_read;
    api->sys_close = cfg_close;
    api->sys_fs_info = vfs_fs_info;
    file_buf = buffer;
    str_ncpy(g_root, "/hd0", sizeof(g_root));
    g_root_len = 4;
    fs->stat = directory;
    fs->unlink = fs->rmdir = mkdir_fs;
    fs->rename = move;
    FAIL_IF(vfs_mount("/hd0/usr", "hd0", "ext2") ||
            vfs_route("/hd0/usr/a", rel, sizeof(rel), 0) != fs || kstrcmp(rel, "/a") ||
            vfs_route("/hd0/db/a", rel, sizeof(rel), 0) == fs, "ordinary usr");
    vfs_umount("/hd0/usr");
    FAIL_IF(usr_guard(0) != 1 || usr_guard("/db") != 1 || usr_guard("/db/a") != 1 ||
            usr_guard("/boot") || dest_kind("/hd0/db/a") != MISSING ||
            dest_kind("/hd0/db2") != FRONT, "usr missing guard");
    vfs_set_usr_rule(bind_usr);
    FAIL_IF(vfs_mount("/hd0/usr/", "hd0", "ext2"), "usr attach");
    FAIL_IF(vfs_route("/hd0/db/a", rel, sizeof(rel), 0) != fs || kstrcmp(rel, "/db/a") ||
            vfs_route("/hd0/usr/a", rel, sizeof(rel), 0) != fs || kstrcmp(rel, "/usr/a"),
            "usr relative path");
    FAIL_IF(vfs_rm("/hd0/db") != VFS_ERR_ISDIR || vfs_rmdir("/hd0/data") != VFS_ERR_INVAL ||
            vfs_rename("/hd0/usr", "/hd0/db/x") != VFS_ERR_INVAL ||
            vfs_rename("/hd0/usr/a", "/hd0/data/a"), "usr entry protection");
    const char *names[] = {"usr", "db", "home", "data", "test"};
    rows = 0;
    FAIL_IF(vfs_ls("/hd0", count_entry, names, 0) || rows != 5, "usr listing");
    real = 2;
    rows = 0;
    names[0] = "db";
    names[1] = "usr";
    FAIL_IF(vfs_ls("/hd0", count_entry, names, 0) || rows != 5, "usr duplicate");
    real = 0;
    FAIL_IF(usr_guard(0) || dest_kind("/hd0/usr") != REAR ||
            dest_kind("/hd0/home/a") != REAR || dest_kind("/u") != OTHER,
            "usr destination");
    const char *covered[] = {"usr", "db", "home", "test", "data"};
    rows = 0;
    FAIL_IF(vfs_mount("/hd0/data", "fd1", "fat") || usr_guard(0) || usr_guard("/db") ||
            dest_kind("/hd0/data") != OTHER || vfs_ls("/hd0", count_entry, covered, 0) ||
            rows != 5, "usr covered entry");
    vfs_umount("/hd0/data");
}

static void boot_split(VfsOps *fs)
{
    fs->part_range = part_range;
    FAIL_IF(vfs_mount("/hd1", "hd1", "ext2"), "automatic hd1");
    boot_usr_mount();
    FAIL_IF(*vfs_devname("/hd1") || kstrcmp(vfs_devname("/usr"), "hd1p1"),
            "usr boot alias");
    FAIL_IF(vfs_mount("/data", "fd1", "fat") || vfs_mkdir("/data/written"),
            "usr fat write");
    vfs_umount("/data");
    vfs_umount("/usr");

    configured = "hd1p2";
    FAIL_IF(vfs_mount("/hd1", "hd1", "ext2"), "automatic hd1 again");
    boot_usr_mount();
    FAIL_IF(kstrcmp(vfs_devname("/hd1"), "hd1") || kstrcmp(vfs_devname("/usr"), "hd1p2"),
            "usr separate partition");
    vfs_umount("/usr");
    FAIL_IF(vfs_mount("/other", "hd1p2", "ext2"), "occupied partition");
    boot_usr_mount();
    FAIL_IF(kstrcmp(vfs_devname("/hd1"), "hd1") || *vfs_devname("/usr"), "usr restore child");
}

int probe(void)
{
    static const struct vfs_device_name names[] = {
        {"fd0", VFS_NAME_EXACT, VFS_DEV_FD, 0, 1},
        {"ud", VFS_NAME_DIGIT_EXACT, VFS_DEV_USB, 0, 2},
        {"fd1", VFS_NAME_EXACT, VFS_DEV_FD, 1, 1},
        {"hd", VFS_NAME_DIGIT_PREFIX, VFS_DEV_HD, 0, 2},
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
    vfs_umount("/a/b");
    split_test(&api, &fs);
    vfs_umount("/hd0/usr");
    boot_split(&fs);
    return 0;
}
