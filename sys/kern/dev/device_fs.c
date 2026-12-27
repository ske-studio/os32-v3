#include "platform_device.h"
#include "ext2.h"
#include "serialfs.h"
#include "dev.h"
#include "vfs.h"

int platform_block_busy(Device *dev, u32 lba, u32 count)
{
    if (dev->bus_type != DEV_BUS_IDE) return 0;
    return vfs_part_busy(dev->bus_id, lba, count) >= 0;
}

#if defined(OS32_FEATURE_LOOP) && !OS32_FEATURE_LOOP
int platform_fat_format(int drv)
{
    (void)drv;
    return -21;
}
#endif

int platform_ext2_format(int drv, u32 sectors)
{
    return ext2_format(drv, sectors);
}

int platform_ext2_format_at(int drv, u32 start_lba, u32 length)
{
    return ext2_format_at(drv, start_lba, length);
}

int platform_serialfs_session_begin(void)
{
    return serialfs_session_begin();
}

int platform_serialfs_session_end(int exit_code)
{
    return serialfs_session_end(exit_code);
}
