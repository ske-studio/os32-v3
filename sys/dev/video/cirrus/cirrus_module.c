#include "sys/dev/video/cirrus/cirrus_display.h"
#include "cirrus_module.h"
#include "cirrus_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "gfx_internal.h"
#include "sys/hal/gfx/gfx_module.h"
#include "kprintf.h"

extern const u32 cirrus_kexports[];
extern const struct module_symbol_contract cirrus_import_contracts[];
extern const struct module_symbol_contract cirrus_export_contracts[];
GfxBackend gfx_backend_cirrus = GFX_BACKEND_ABSENT;
static const CirrusModuleContext context = {
    &gfx_backend_cirrus, &gfx_counters,
    &gfx_current_height, &gfx_flip_enabled, &gfx_display_page
};

static struct gfx_module mod = {
    .backend = &gfx_backend_cirrus, .context = &context
};

static int cirrus_detach(struct module_record *r)
{
    (void)r;
    /* A selected HAL may still be used by graphics/leases. Keep the body and
     * registration until it is no longer selected. DEVICE windows are core
     * reservations, never module-owned pages. No IRQ/tick/system DMA here. */
    if (mod.registered && g_backend == &gfx_backend_cirrus) return 0;
    gfx_module_withdraw(&mod);
    return 1;
}

int cirrus_module_load(void)
{
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_CIRRUS_MOD, .name = "cirrus",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, CIRRUS_MODULE_ABI_GEN,
            pair, CIRRUS_MODULE_OPS_VERSION, pair_valid,
            CIRRUS_IMPORT_COUNT, cirrus_import_contracts, cirrus_export_contracts,
            MODULE_ID_CIRRUS
        },
        .imports = cirrus_kexports,
        .lifecycle = {.detach = cirrus_detach}
    };
    int rc = gfx_module_load(&mod, &request);
    kprintf(KLOG_ATTR, "[cirrus] module rc=%d pair=%08x registered=%d\n",
            rc, pair, mod.registered);
    return rc;
}
