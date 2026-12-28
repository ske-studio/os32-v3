#include "fatx_module.h"
#include "../../kern/module/module_runtime.h"
#include "fatx_imports.h"
#include "config.h"
#include "kprintf.h"

static void *fatx_first_mount(int dev_id);
static VfsOps fatx_ops = {.name = "fat", .mount = fatx_first_mount};
static FatxModuleApi candidate;

static int fatx_start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r;
    (void)exports;
    int (*init)(FatxModuleApi *) = (int (*)(FatxModuleApi *))(uptr)entry;
    return init(&candidate) ? MODULE_INIT_FAILED : 0;
}

static int fatx_load(void)
{
    if (fatx_ops.mount != fatx_first_mount) return 1;
    struct module_handle fatx_handle;
    int rc = module_part_load(&fatx_request,
        &(struct module_lifecycle){.start = fatx_start}, 0, &fatx_handle);
    module_part_log("fatx", rc);
    if (rc) return 0;
    fatx_ops = *candidate.ops;
    fatx_ops.name = "fat";
    return 1;
}

static void *fatx_first_mount(int dev_id)
{
    int type = VFS_MOUNT_DEV_TYPE(dev_id);
    if (type != VFS_DEV_LOOP && type != VFS_DEV_USB &&
        !(type == VFS_DEV_HD && VFS_HD_PART(dev_id))) return 0;
    return fatx_load() ? fatx_ops.mount(dev_id) : 0;
}

int platform_fat_format(int drv)
{
    if ((unsigned)drv > 255 || !VFS_HD_PART(drv)) return -10;
    int unit = VFS_HD_UNIT(drv);
    struct fat_part part;
    int rc = platform_fat_part(unit, VFS_HD_PART(drv), 1, &part);
    if (rc) return rc == -1 ? -19 : rc;
    if (part.sectors < 65536 || (!part.fat32 && part.sectors > 4193280)) return -10;
    if (vfs_part_busy(unit, part.start, part.sectors) >= 0) return -17;
    if (!fatx_load()) return -4;
    return candidate.format(unit, &part);
}

int fatx_resident_init(void)
{
    return vfs_register_fs(&fatx_ops);
}
