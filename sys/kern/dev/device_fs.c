#include "platform_device.h"
#include "ext2.h"
#include "serialfs.h"
#include "dev.h"
#include "vfs.h"
#include "install_access.h"

int platform_block_busy(Device *dev, u32 lba, u32 count)
{
    if (dev->bus_type != DEV_BUS_IDE) return 0;
    const struct install_medium *medium = platform_install_medium();
    u32 unit = dev->bus_id, physical = lba;
    if (medium) {
        u32 generation;
        Device *parent;
        int ordinary;
        if (medium->resolve(dev, lba, count, 1, &unit, &physical,
                            &generation, &parent, &ordinary) < 0) return 1;
    }
    return vfs_part_busy(unit, physical, count) >= 0;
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
