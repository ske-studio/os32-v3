#include "root_boot.h"
#include "loop_contract.h"
#include "sys/fs/fat/fatx_module.h"
#include "ide_boot.h"
#include "kprintf.h"
#include "sys/fs/ext2/ext2.h"
#include "sys/fs/vfs.h"
#include "sys/fs/vfs_device.h"
#include "lib/path.h"

int pm_root_boot(const struct boot_root_image *image)
{
    static const struct vfs_device_name names[] = {
        {"cd", VFS_NAME_DIGIT_PREFIX, VFS_DEV_CD, 0, VFS_DEV_UNIT_MAX},
        {"hd", VFS_NAME_DIGIT_PREFIX, VFS_DEV_HD, 0, VFS_DEV_UNIT_MAX},
        {"lo", VFS_NAME_DIGIT_EXACT, VFS_DEV_LOOP, 0, LOOP_MAX_SLOTS},
        {"ud", VFS_NAME_DIGIT_EXACT, VFS_DEV_USB, 0, 2},
        {"rd", VFS_NAME_DIGIT_PREFIX, VFS_DEV_RAM, 0, 4},
        {"COM1", VFS_NAME_EXACT, VFS_DEV_SERIAL, 0, 1},
        {"LAN", VFS_NAME_EXACT, VFS_DEV_SERIAL, 0, 1},
    };
    int rc;

    vfs_device_names_register(names, sizeof(names) / sizeof(names[0]));
    rc = boot_root_fs_init();
    if (!rc) rc = ext2_init();
    if (rc) return rc;
    if (!image) {
        char name[] = "hd0";
        name[2] += pm_root_unit;
        rc = vfs_mount("/", name, "ext2");
    } else {
        rc = boot_root_start(image);
    }
    if (rc) return rc;
    rc = fatx_resident_init();
    if (rc) return rc;
    rc = path_set_drive(vfs_devname("/"));
    if (rc && !image) kprintf(KLOG_ATTR, "[boot] root hd%d path rc=%d\n", pm_root_unit, rc);
    return rc;
}
