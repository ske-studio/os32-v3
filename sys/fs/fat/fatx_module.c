#include "fatx_module.h"
#include "../../kern/module/module_runtime.h"
#include "fatx_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "kprintf.h"

extern const u32 fatx_kexports[];
extern const struct module_symbol_contract fatx_import_contracts[];
extern const struct module_symbol_contract fatx_export_contracts[];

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

static void *fatx_first_mount(int dev_id)
{
    int type = VFS_MOUNT_DEV_TYPE(dev_id);
    if (type != VFS_DEV_LOOP && type != VFS_DEV_USB) return 0;
    struct module_handle fatx_handle;
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_FATX_MOD, .name = "fatx",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, FATX_MODULE_ABI_GEN,
            pair, FATX_MODULE_OPS_VERSION, pair_valid,
            FATX_IMPORT_COUNT, fatx_import_contracts, fatx_export_contracts,
            MODULE_ID_FATX
        },
        .imports = fatx_kexports,
        .lifecycle = {.start = fatx_start}
    };
    int rc = module_load(&request, &fatx_handle);
    if (!rc) rc = module_start(fatx_handle);
    kprintf(KLOG_ATTR, "[fatx] module rc=%d\n", rc);
    if (rc) return 0;
    fatx_ops = *candidate.ops;
    fatx_ops.name = "fat";
    return fatx_ops.mount(dev_id);
}

int fatx_resident_init(void)
{
    return vfs_register_fs(&fatx_ops);
}
