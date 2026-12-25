#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "fatx_module.h"
#include "fatx_diskio.h"
#include "kmalloc.h"
#include "kstring.h"
#include "kprintf.h"
#include "os_time.h"
#include "wall_time.h"
#include "fatfs_vfs_read_cache.inc"
#include "fatfs_fattime.inc"

#define FAT_VOLUME_PREFIX_LEN 2
#define FAT_VOLUME_NAME_CAP 4
#define FAT_RESERVED_CLUSTERS 2

typedef struct {
    FATFS fatfs;
    FatReadCache read_cache;
    char vol[FAT_VOLUME_NAME_CAP];
    int dev_id, pdrv, stale;
    u32 media_gen, start, sectors;
} FatFsCtx;

static Device *mount_device(int id)
{
    return fatx_device(VFS_MOUNT_DEV_TYPE(id), VFS_MOUNT_DEV_ID(id));
}

static int backing_stale(int id, Device *d)
{
    return VFS_MOUNT_DEV_TYPE(id) == VFS_DEV_LOOP &&
           dev_block_ioctl(d, DEV_BLOCK_BACKING_STALE, 0) > 0;
}

static void fatx_expire(FatFsCtx *fc)
{
    vfs_fd_stale_mount(fc);
    rc_invalidate_all(&fc->read_cache);
    f_mount(0, fc->vol, 0);
    fatx_vol_expire(fc->pdrv);
    fc->stale = 1;
}

static int fatx_resource_check(void *ctx, u32 *gen)
{
    FatFsCtx *fc = ctx;
    Device *d = mount_device(fc->dev_id);
    if (!d) return VFS_ERR_IO;
    int rc = dev_media_check(d, gen);
    if (rc < 0) {
        rc_invalidate_all(&fc->read_cache);
        return rc;
    }
    if (fc->stale) return VFS_ERR_STALE;
    if (*gen != fc->media_gen || backing_stale(fc->dev_id, d)) {
        fatx_expire(fc);
        return VFS_ERR_STALE;
    }
    return VFS_OK;
}

static void fatx_write_recover(FatFsCtx *fc)
{
    u32 gen;
    rc_invalidate_all(&fc->read_cache);
    Device *d = mount_device(fc->dev_id);
    if (!d || dev_media_check(d, &gen) < 0 || gen != fc->media_gen ||
        backing_stale(fc->dev_id, d)) {
        fatx_expire(fc);
        return;
    }
    f_mount(0, fc->vol, 0);
    f_mount(&fc->fatfs, fc->vol, 1);
}

#define FAT_VFS_NAME_RULE VFS_NAME_RULE_WIN32
#define FAT_VFS_WRITE_RECOVER(fc) fatx_write_recover(fc)
#include "fatfs_vfs_ops.inc"

static void *fatx_mount(int id)
{
    int type = VFS_MOUNT_DEV_TYPE(id);
    struct fat_part part = {0};
    if (type == VFS_DEV_HD) {
        if (!VFS_HD_PART(id) ||
            platform_fat_part(VFS_HD_UNIT(id), VFS_HD_PART(id), 0, &part)) return 0;
    } else if (type != VFS_DEV_LOOP && type != VFS_DEV_USB) return 0;
    Device *d = mount_device(id);
    u32 gen;
    if (!d || dev_media_check(d, &gen) < 0 || backing_stale(id, d)) return 0;
    int pdrv = fatx_vol_take(type, VFS_MOUNT_DEV_ID(id), part.start, part.sectors);
    if (pdrv < 0) return 0;
    FatFsCtx *fc = kzalloc(sizeof(*fc));
    if (!fc) {
        fatx_vol_drop(pdrv);
        return 0;
    }
    fc->start = part.start;
    fc->sectors = part.sectors;
    fc->dev_id = id;
    fc->pdrv = pdrv;
    fc->vol[0] = '0' + pdrv;
    fc->vol[1] = ':';
    if (f_mount(&fc->fatfs, fc->vol, 1) != FR_OK) {
        f_mount(0, fc->vol, 0);
        kfree(fc);
        fatx_vol_drop(pdrv);
        return 0;
    }
    fc->media_gen = gen;
    static const char *const types[] = {"", "FAT12", "FAT16", "FAT32",
#if FF_FS_EXFAT
        "exFAT",
#endif
    };
    char name[8];
    fatx_dev_name(name, type, VFS_MOUNT_DEV_ID(id));
    kprintf(KLOG_ATTR, "[fatx] mounted: %s %s ss=%d\n", name,
            types[fc->fatfs.fs_type], fc->fatfs.ssize);
    return fc;
}

static void fatx_umount(void *ctx)
{
    FatFsCtx *fc = ctx;
    rc_drop_on_umount(&fc->read_cache);
    f_mount(0, fc->vol, 0);
    fatx_vol_drop(fc->pdrv);
    kfree(fc);
}

static int fatx_is_mounted(void *ctx)
{
    return ctx != 0;
}

static u8 fatx_name_fold(u8 c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* Compare directory entries, including empty files with no first cluster. */
typedef struct {
    int directory;
    DWORD cluster, offset;
} FatxIdentity;

static int fatx_identity(FatFsCtx *fc, const char *path, FatxIdentity *id)
{
    char full[VFS_MAX_PATH];
    int rc = ff_make_path(fc, path, full, sizeof(full));
    if (rc) return rc;
    FIL file;
    FRESULT fr = f_open(&file, full, FA_READ);
    if (fr == FR_OK) {
#if FF_FS_EXFAT
        if (fc->fatfs.fs_type == FS_EXFAT)
            *id = (FatxIdentity){0, file.obj.c_scl, file.obj.c_ofs};
        else
#endif
            *id = (FatxIdentity){0, file.dir_sect, file.dir_ptr - fc->fatfs.win};
        f_close(&file);
        return 1;
    }
    if (fr != FR_NO_FILE && fr != FR_INVALID_NAME && fr != FR_NO_PATH)
        return ff_to_vfs(fr);
    DIR dir;
    fr = f_opendir(&dir, full);
    if (fr == FR_NO_PATH || fr == FR_NO_FILE) return 0;
    if (fr != FR_OK) return ff_to_vfs(fr);
    *id = (FatxIdentity){1, dir.obj.sclust, 0};
    f_closedir(&dir);
    return 1;
}

static int fatx_same_file(void *ctx, const char *first, const char *second)
{
    FatxIdentity a, b;
    int rc = fatx_identity(ctx, first, &a);
    if (rc <= 0) return rc;
    rc = fatx_identity(ctx, second, &b);
    if (rc <= 0) return rc;
    return a.directory == b.directory && a.cluster == b.cluster && a.offset == b.offset;
}

static void fatx_part_range(void *ctx, u32 *start, u32 *sectors)
{
    FatFsCtx *fc = ctx;
    *start = fc->start;
    *sectors = fc->sectors;
}

static int fatx_format(int unit, const struct fat_part *part)
{
    int slot = fatx_vol_take(VFS_DEV_HD, unit, part->start, part->sectors);
    if (slot < 0) return -17;
    int rc = -5;
    BYTE *work = kzalloc(4096);
    if (work) {
        char vol[] = {'0' + slot, ':', 0};
        MKFS_PARM options = {
            .fmt = FM_SFD | (part->fat32 ? FM_FAT32 : FM_FAT), .n_fat = 2
        };
        FRESULT result = f_mkfs(vol, &options, work, 4096);
        rc = result == FR_MKFS_ABORTED ? -10 : -19;
        if (result == FR_OK && disk_read(slot, work, 0, 1) == RES_OK) {
            /* FM_SFD sees a zero-based volume. Restore the disk geometry. */
            work[24] = part->spt;
            work[25] = part->spt >> 8;
            work[26] = part->heads;
            work[27] = part->heads >> 8;
            for (int i = 0; i < 4; ++i) work[28 + i] = part->start >> (8 * i);
            if (disk_write(slot, work, 0, 1) == RES_OK &&
                (!part->fat32 || disk_write(slot, work, 6, 1) == RES_OK)) rc = 0;
        }
        kfree(work);
    }
    fatx_vol_drop(slot);
    return rc;
}

static VfsOps ops = {
    .part_range = fatx_part_range,
    .name = "fat", .mount = fatx_mount, .umount = fatx_umount,
    .is_mounted = fatx_is_mounted, .list_dir = fatfs_vfs_list,
    .mkdir = fatfs_vfs_mkdir, .rmdir = fatfs_vfs_rmdir,
    .read_file = fatfs_vfs_read, .write_file = fatfs_vfs_write,
    .unlink = fatfs_vfs_unlink, .rename = fatfs_vfs_rename,
    .get_file_size = fatfs_vfs_get_size, .read_stream = fatfs_vfs_read_stream,
    .write_stream = fatfs_vfs_write_stream, .sync = fatfs_vfs_sync,
    .total_blocks = fatfs_vfs_total_blocks, .free_blocks = fatfs_vfs_free_blocks,
    .block_size = fatfs_vfs_block_size, .stat = fatfs_vfs_stat,
    .name_fold = fatx_name_fold, .resource_check = fatx_resource_check,
    .same_file = fatx_same_file
};

int fatx_module_init(FatxModuleApi *out)
{
    out->ops = &ops;
    out->format = fatx_format;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(FatxModuleApi *);
} fatx_module_ops = {FATX_MODULE_OPS_VERSION, fatx_module_init};
