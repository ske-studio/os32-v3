#include "../../fs/ide_limits.h"
#include "../../fs/ext2/ext2_priv.h"
#include "ext2_medium_contract.h"
#include "ide_contract.h"
#include "platform_device.h"
#include "kprintf.h"

#define EXT2_DEVICE_NAME_CAP 8

Device *ext2_dev_for(int ide_drive)
{
    char devname[EXT2_DEVICE_NAME_CAP];
    devname[0] = 'h';
    devname[1] = 'd';
    int unit = (unsigned)ide_drive <= 255 ? VFS_HD_UNIT(ide_drive) : VFS_MOUNT_DEV_ID(ide_drive);
    devname[2] = (char)('0' + unit);
    devname[3] = '\0';
    return dev_find(devname);
}

int platform_ext2_resolve(int ide_drive, Device **dev, u32 *base, u32 *len)
{
    int ret;
    const struct ext2_medium_ops *loop = ext2_loop_medium(ide_drive);
    if (loop) {
        ret = loop->find_part(ide_drive, base, len, NULL);
        if (ret == EXT2_OK) *dev = loop->dev(ide_drive);
        return ret;
    }
    if ((unsigned)ide_drive <= 255 && VFS_HD_PART(ide_drive)) {
        *dev = ext2_dev_for(ide_drive);
        if (!*dev) return EXT2_ERR_IO;
        return platform_part_resolve(VFS_HD_UNIT(ide_drive), VFS_HD_PART(ide_drive), 0, base, len, NULL);
    }
    if (ide_drive < 0 || ide_drive >= VFS_DEV_UNIT_MAX) return EXT2_ERR_IO;
    if (!dev_raw_disk(ide_drive)) return EXT2_ERR_IO;

    /* Device API ポインタを取得 */
    *dev = ext2_dev_for(ide_drive);
    if (!*dev) return EXT2_ERR_IO;

    ret = platform_part_resolve(ide_drive, 0, 0, base, len, NULL);
    if (ret != EXT2_OK) return ret;
    kprintf(KLOG_ATTR, "[EXT2] hd%d: partition LBA %u +%u\n", ide_drive, *base, *len);
    return EXT2_OK;
}

static int ide_total_sectors(int drv, u32 *out)
{
    struct platform_disk_geometry info;
    if (dev_block_ioctl(dev_raw_disk(drv & FS_IDE_DRIVE_ID_MASK), DEV_BLOCK_GEOMETRY, &info) != IDE_OK) return EXT2_ERR_IO;
    *out = info.total_sectors;
    return EXT2_OK;
}

static int ide_find_part(int ide_drive, u32 *start, u32 *len, int *later)
{
    if ((unsigned)ide_drive > 255) return EXT2_ERR_INVAL;
    return platform_part_resolve(VFS_HD_UNIT(ide_drive), VFS_HD_PART(ide_drive),
                                 1, start, len, later);
}

static int disk_present(int unit)
{
    return dev_raw_disk(unit & FS_IDE_DRIVE_ID_MASK) != 0;
}

static int disk_range_ok(int unit, u32 lba, u32 count)
{
    struct dev_range r = {lba, count};
    return dev_block_ioctl(dev_raw_disk((unsigned)unit <= 255 ? VFS_HD_UNIT(unit) : unit), DEV_BLOCK_RANGE, &r) == 1;
}

const struct ext2_medium_ops ext2_medium_ide_ops = {
    .present = disk_present,
    .total_sectors = ide_total_sectors,
    .find_part = ide_find_part,
    .range_ok = disk_range_ok,
    .dev = ext2_dev_for,
    .after_write = ext2_read_cache_reset,
    .min_lba = EXT2_FMT_MIN_LBA,
};
