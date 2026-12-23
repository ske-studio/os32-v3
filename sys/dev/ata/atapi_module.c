#include "atapi_module.h"
#include "atapi_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "kprintf.h"

extern const u32 atapi_kexports[];
extern const struct module_symbol_contract atapi_import_contracts[];
extern const struct module_symbol_contract atapi_export_contracts[];

static struct module_handle atapi_handle;
static AtapiModuleApi candidate;

static int atapi_start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r;
    (void)exports;
    int (*init)(AtapiModuleApi *) = (int (*)(AtapiModuleApi *))(uptr)entry;
    return init(&candidate) ? MODULE_INIT_FAILED : 0;
}

int atapi_module_load(void)
{
    if (atapi_handle.generation) return MODULE_BUSY;
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_ATAPI_MOD, .name = "atapi",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, ATAPI_MODULE_ABI_GEN,
            pair, ATAPI_MODULE_OPS_VERSION, pair_valid,
            ATAPI_IMPORT_COUNT, atapi_import_contracts, atapi_export_contracts,
            MODULE_ID_ATAPI
        },
        .imports = atapi_kexports,
        .lifecycle = {.start = atapi_start}
    };
    int rc = module_load(&request, &atapi_handle);
    if (!rc) rc = module_start(atapi_handle);
    if (rc == MODULE_INIT_FAILED) return rc;
    if (!rc) rc = dev_register_cd(candidate.device, -1);
    kprintf(KLOG_ATTR, "[atapi] module rc=%d pair=%08x\n", rc, pair);
    return rc;
}
