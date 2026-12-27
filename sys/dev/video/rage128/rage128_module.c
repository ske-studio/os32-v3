#include "rage128_module.h"
#include "rage128_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "sys/hal/gfx/gfx_module.h"

extern const u32 rage128_kexports[];
extern const struct module_symbol_contract rage128_import_contracts[];
extern const struct module_symbol_contract rage128_export_contracts[];
GfxBackend gfx_backend_rage128 = GFX_BACKEND_ABSENT;

int rage128_module_load(const struct rage128_context *ctx)
{
    static struct gfx_module mod = {.backend = &gfx_backend_rage128};
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_RAGE128_MOD, .name = "rage128",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, RAGE128_MODULE_ABI_GEN,
            pair, RAGE128_MODULE_OPS_VERSION, pair_valid,
            RAGE128_IMPORT_COUNT, rage128_import_contracts, rage128_export_contracts,
            MODULE_ID_RAGE128
        },
        .imports = rage128_kexports
    };
    mod.context = ctx;
    return gfx_module_load(&mod, &request);
}
