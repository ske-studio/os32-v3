#include "boot_mark.h"
#include "ext2.h"
#include "ext2_ctx.h"
#include "platform_device.h"
#include "reboot.h"
#include "vfs.h"

static Ext2Ctx *marked_root;

void boot_settled(void)
{
    if (!marked_root) return;
    ext2_boot_mark(marked_root, 0);
    marked_root = NULL;
}

static int clear_on_reboot(void *context)
{
    (void)context;
    boot_settled();
    return 0;
}

void boot_mark_set(void)
{
    static struct reboot_hook hook = { .run = clear_on_reboot };
    Ext2Ctx *root = ext2_check_root();
    VfsStat st;
    if (!root || vfs_stat_wide("/boot/rescue.img", &st) != VFS_OK) return;
    if (ext2_boot_mark(root, 1) != EXT2_OK) return;
    (void)platform_ide_flush(root->drive_num); /* IDENTIFY で対応を確かめてから送る口 */
    marked_root = root;
    sys_register_reboot(&hook);
}
