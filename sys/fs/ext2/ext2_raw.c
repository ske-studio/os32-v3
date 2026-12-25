#include "ext2_priv.h"
#include "platform_ext2.h"
#include "sys/kern/exec/exec.h"

/* One foreground check. Never keep a mount context across umount. */
static Device *medium;
static u32 start, length;
static int writable;
static Ext2Ctx *raw_root;

void ext2_raw_reset(void)
{
    medium = 0;
    raw_root = 0;
}

int ext2_raw_open(const char *dev, int write, u32 *sectors)
{
    int type = 0, id = 0, state = 0;
    void *ctx;
    Device *disk;
    ext2_raw_reset();
    if (!dev || !sectors || (unsigned)write > 1)
        return VFS_ERR_INVAL;
    const char *path = dev[0] == '/' ? dev : 0;
    if (!path && (vfs_dev_parse(dev, &type, &id) ||
                  (type != VFS_DEV_HD && type != VFS_DEV_LOOP)))
        return VFS_ERR_INVAL;
    const char *prefix = vfs_fsck_prefix(path, type, id, &ctx);
    if (path && !prefix) return VFS_ERR_NOMOUNT;
    if (prefix && kstrcmp(vfs_fstype(prefix), "ext2"))
        return OS32_EXT2_NOT_EXT2;
    if (write && !exec_disk_write_allowed()) return OS32_ERR_NOSYS;
    if (!prefix) {
        int drive = VFS_MOUNT_DEV_ENCODE(type, id);
        int rc = platform_ext2_resolve(drive, &disk, &start, &length);
        if (rc) return rc == EXT2_ERR_IO ? VFS_ERR_IO : VFS_ERR_INVAL;
        if (type == VFS_DEV_HD) {
            int slot = vfs_part_busy(VFS_HD_UNIT(id), platform_ext2_physical(drive, start), length);
            if (slot >= 0) {
                const char *mounted = vfs_part_prefix(slot);
                if (mounted && !kstrcmp(mounted, "/")) {
                    ctx = ext2_check_root();
                    if (ctx) prefix = mounted;
                }
                if (write && !prefix) return VFS_ERR_BUSY;
            }
        }
    }
    if (prefix) {
        Ext2Ctx *ec = ctx;
        if (!ec || !ec->mounted) return VFS_ERR_NOMOUNT;
        state = !kstrcmp(prefix, "/") ? 2 : 1;
        if (write && state == 1 && vfs_fd_mount_busy(ctx, 0)) return VFS_ERR_BUSY;
        if (state == 2 && ec->check_window) {
            state = 3;
            if (write) raw_root = ec;
        }
        disk = ec->dev;
        start = ec->base_lba;
        length = ec->part_len;
    }
    if (!disk || !length || length - 1 > U32_MAX - start) return VFS_ERR_INVAL;
    writable = write && !state;
    medium = disk;
    *sectors = length;
    return state;
}

int ext2_raw_io(int write, u32 sector, u32 count, void *buf)
{
    if (!medium || !buf || (unsigned)write > 1 || !count ||
        count > U32_MAX / 512 || sector >= length || count > length - sector)
        return VFS_ERR_INVAL;
    if (!write) return dev_blk_read_lba(medium, start + sector, count, buf);
    if ((!writable && !(raw_root && raw_root->check_window)) ||
        !exec_disk_write_allowed()) return VFS_ERR_BUSY;
    int rc = dev_blk_write_lba(medium, start + sector, count, buf);
    if (!rc && raw_root) raw_root->raw_written = 1;
    return rc;
}

Ext2Ctx *ext2_check_root(void)
{
    void *ctx;
    if (!vfs_fsck_prefix("/", 0, 0, &ctx) || kstrcmp(vfs_fstype("/"), "ext2"))
        return 0;
    return ctx;
}

int ext2_check_request(const char *dev, int mode)
{
    u32 sectors;
    if (mode != 1 && mode != 2) return VFS_ERR_INVAL;
    int state = ext2_raw_open(dev, 1, &sectors);
    if (state != 2) return state < 0 ? state : VFS_ERR_INVAL;
    return ext2_check_mark(ext2_check_root(), mode);
}
