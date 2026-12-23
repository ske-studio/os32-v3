#include "sys/dev/net/gem/gem.h"
#include "sys/net/nic_module.h"
#include "gem_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "sys/kern/module/module.h"
#include "kprintf.h"

extern const u32 gem_kexports[];
extern const struct module_symbol_contract gem_import_contracts[], gem_export_contracts[];
static struct nic_slot slot;
const struct NicDriver *gem_driver_get(struct GemWhere *where)
{
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = { .path = SYS_GEM_MOD, .name = "gem",
        .policy = { KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, GEM_MODULE_ABI_GEN, pair, GEM_MODULE_OPS_VERSION, pair_valid,
                    GEM_IMPORT_COUNT, gem_import_contracts, gem_export_contracts, MODULE_ID_GEM },
        .imports = gem_kexports };
    int rc = nic_module_load(&slot, &request, where);
    kprintf(KLOG_ATTR, "[gem] module rc=%d pair=%08x\r\n", -rc, pair);
    return rc ? 0 : &slot.drv;
}
