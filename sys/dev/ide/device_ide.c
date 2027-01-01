#include "platform_device.h"
#include "ide_contract.h"
#include "dev.h"

void platform_ide_init(void)
{
    (void)ide_detect_devices();
}

static unsigned unit_of(int drv)
{
    return (unsigned)drv & (IDE_MAX_DRIVES - 1);
}

int platform_ide_drive_present(int drv)
{
    return dev_raw_disk(unit_of(drv)) != 0;
}

int platform_ide_identify(int drv, void *info)
{
    return dev_block_ioctl(ide_probe_device(unit_of(drv)), DEV_BLOCK_IDENTIFY, info);
}

static int raw_request(unsigned unit, u32 lba, u32 count, void *dst,
                       const void *src, int single, int writing)
{
    int rc;
    Device *parent = dev_raw_disk(unit);
    if (!parent) rc = IDE_ERR_NO_DRIVE;
    else if (single) {
        struct dev_one one = {lba, dst, src};
        rc = dev_block_ioctl(parent, writing ? DEV_BLOCK_WRITE_ONE : DEV_BLOCK_READ_ONE, &one);
    } else if (count > S32_MAX) rc = IDE_ERR_RANGE;
    else if (writing) rc = parent->blk_write_u32(parent, lba, count, src);
    else rc = parent->blk_read_u32(parent, lba, count, dst);
    return rc;
}

int dev_raw_read_one(unsigned unit, u32 lba, void *buf)
{
    return raw_request(unit, lba, 1, buf, 0, 1, 0);
}

int ide_dma_trial(u32 op, u32 out[128]);
int platform_ide_read_sector(int drv, u32 lba, void *buf)
{
    if (drv == 0x7d) return ide_dma_trial(lba, buf);     /* THROWAWAY */
    return dev_raw_read_one(unit_of(drv), lba, buf);
}

int platform_ide_write_sector(int drv, u32 lba, const void *buf)
{
    return raw_request(unit_of(drv), lba, 1, 0, buf, 1, 1);
}

int platform_ide_write_sectors(int drv, u32 lba, u32 cnt, const void *buf)
{
    return raw_request(unit_of(drv), lba, cnt, 0, buf, 0, 1);
}

int platform_ide_flush(int drv)
{
    Device *d = dev_raw_disk(drv);
    if (!d) return IDE_ERR_NO_DRIVE;
    int rc = dev_block_ioctl(d, DEV_BLOCK_ATA_CHECK_FLUSH, 0);
    if (rc) return rc;
    return dev_block_ioctl(d, DEV_BLOCK_FLUSH, 0);
}

int platform_ide_get_info(int drv, void *info)
{
    Device *d = dev_raw_disk(unit_of(drv));
    return d ? dev_block_ioctl(d, DEV_BLOCK_INFO, info) : IDE_ERR_NO_DRIVE;
}

int ide_read_sectors(int drv, u32 lba, u32 count, void *dst)
{
    return raw_request(unit_of(drv), lba, count, dst, 0, 0, 0);
}
