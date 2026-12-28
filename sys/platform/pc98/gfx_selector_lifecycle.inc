/* PC-98 init failure/route policy, moved from gfx_core.c. */
#include "gfx_emergency.h"
#include "video/pc98_route.h"
#include "video/splash_raster.h"

int display_provider_init_failed(GfxBackend *backend)
{
    if (backend == &gfx_backend_trident) {
        GFX_ScreenInfo info;
        int rc = backend->query ? backend->query(&info) : OS32_ERR_NOSYS;
        int restore_rc = gfx_return_emergency(GFX_EMERGENCY_KERNEL_OWNER, rc);
        kprintf(KLOG_ATTR, "[gfx] trident stage=init rc=%d restore=%d\n", rc, restore_rc);
        /* Trident's D:738 byte write 00 precedes Restore. Do not
         * substitute route_set(): it can omit a write and read back.
         * PC98_ROUTE_MASK=3 also rejects Trident's Enable value 02. */
        if (restore_rc || (pc98_route_safe && !pc98_route_safe())) return -1;
    }
    if (backend == &gfx_backend_geforce && !pc98_route_safe()) return -1;
    kprintf(KLOG_ATTR, "[gfx] backend=%s init failed -> pc98\n", backend->name);
    /* この起動では標準の画面を使う。設定ファイルは変えない。 */
    gfx_set_backend_pref(LEDGER_SF_PC98);
    return 0;
}

int display_provider_idle_safe(int pref)
{
    return (pref != LEDGER_SF_GEFORCE && pref != LEDGER_SF_TRIDENT) ||
           !pc98_route_safe || pc98_route_safe();
}

void display_provider_raster_reset(void)
{
    pc98_splash_raster_reset();
}

int display_provider_restore_fallback(GfxBackend *backend)
{
    return backend == &gfx_backend_geforce && pc98_route_safe();
}

u32 display_provider_ver_kind(const GfxBackend *backend)
{
    /* Boot prepared a fallback before the Cirrus module was loaded. */
    int pref = display_provider_preference();
    if (!gfx_cirrus_probed() &&
        (pref == GFX_PREF_AUTO || pref == LEDGER_SF_CIRRUS) &&
        &gfx_backend_cirrus && gfx_backend_cirrus.init &&
        ledger_surface_find(LEDGER_SF_CIRRUS, LEDGER_ROLE_CLIENT))
        return GFX_VER_UNKNOWN;
    return display_provider_ledger(backend);
}
