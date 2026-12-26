/* PC-98 display provider: backend candidates, the GFX= preference, probing and
 * the 9801 fallback. (第 5 段 B4: sys/hal/gfx/gfx_core.c から移した。順と条件は不変。)
 * 標準 4 面へ移る時は、選択前に Trident の出力を戻す。 */
#include "sys/platform/pc98/video/pc98_kind.h"
#include "sys/platform/pc98/video/pegc_kind.h"
#include "sys/dev/video/cirrus/cirrus_kind.h"
#include "sys/dev/video/geforce/geforce_kind.h"
#include "sys/dev/video/trident/trident_kind.h"
#include "gfx_config.h"
#include "os32_gfx2.h"
#include "sys/dev/video/trident/trident_display.h"
#include "sys/dev/video/cirrus/cirrus_display.h"
#include "sys/dev/char/np2sysp.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "sys/platform/pc98/video/planar_native.h"
#include "display_provider.h"
#include "gfx_lifecycle.h"
#include "geforce_contract.h"
#include "kcg_contract.h"
#include "os32_kapi_shared.h"
#include "pgalloc.h"      /* LEDGER_SF_* */
#include "kprintf.h"

#include "sys/hal/gfx/v2/gfx2_int.h"
_Static_assert(GFX2_KIND_PC98 == LEDGER_SF_PC98, "pc98 ledger kind");
static GfxSyncCtx *pc98_sync[2];
_Static_assert(GFX2_KIND_PEGC == LEDGER_SF_PEGC, "pegc ledger kind");
static GfxSyncCtx *pegc_sync[2];
_Static_assert(GFX2_KIND_CIRRUS == LEDGER_SF_CIRRUS, "cirrus ledger kind");
static GfxSyncCtx *cirrus_sync[2];
_Static_assert(GFX2_KIND_GEFORCE == LEDGER_SF_GEFORCE, "geforce ledger kind");
static GfxSyncCtx *geforce_sync[2];
_Static_assert(GFX2_KIND_TRIDENT == LEDGER_SF_TRIDENT, "trident ledger kind");
static GfxSyncCtx *trident_sync[2];

static int geforce_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    return gfx_backend_geforce.native_ops->palette(provider, first, count, rgb);
}

static int trident_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    return gfx_backend_trident.native_ops->palette(provider, first, count, rgb);
}

/* The built-in PEGC v2 palette accepts the session's effective RGB888 table. */
static int pegc_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    GfxBackend *be = provider;
    return be->v2->palette(be->v2->ctx, first, count, rgb);
}

static int cirrus_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    return gfx_backend_cirrus.native_ops->palette(provider, first, count, rgb);
}

/* AUTO は Cirrus、PEGC、標準の順。PCI は明示指定のみ。 */
static const struct gfx_provider g_backend_list[] = {
    { .leave_on_switch = true, .v1 = &gfx_backend_trident, .kind = GFX2_KIND_TRIDENT, .sync = trident_sync, .fixed_scan = true,
      .software_ops = &gfx2_v1_shim, .apply_palette = trident_session_palette,
      .driver = "trident", .connector_type = GFX2_CONN_VGA,
      .overlay_hw = 3,
      .shim_scanout_formats = (1UL << GFX2_FMT_INDEX8) | (1UL << GFX2_FMT_RGB565) | (1UL << GFX2_FMT_XRGB8888) }, /* Explicit selection only. */
    { .leave_on_switch = false, .v1 = &gfx_backend_geforce, .kind = GFX2_KIND_GEFORCE, .sync = geforce_sync, .scan_pool = GFX2_POOL_VRAM,
      .ext2d_hw = (1u << GFX2_EXT_MASKED_ROP) | (1u << GFX2_EXT_COMPOSITE),
      .tiled_surface_hw = 1u, .reserved_3d_hw = 0x7ffu,
      .software_ops = &gfx2_v1_shim, .apply_palette = geforce_session_palette, .driver = "geforce", .connector_type = GFX2_CONN_VGA,
      .shutdown_on_switch = true, .stop_before_detach = true }, /* Explicit selection only. */
    { .leave_on_switch = false, .v1 = &gfx_backend_cirrus, .kind = GFX2_KIND_CIRRUS, .sync = cirrus_sync, .fixed_scan = true,
      .software_ops = &gfx2_v1_shim, .apply_palette = cirrus_session_palette, .driver = "cirrus", .connector_type = GFX2_CONN_VGA }, /* Cirrus GD54xx アクセラレータ (H3)。ID 5Bh のみ */
    { .leave_on_switch = false, .v1 = &gfx_backend_pegc, .kind = GFX2_KIND_PEGC, .sync = pegc_sync, .fixed_scan = true,
      .apply_palette = pegc_session_palette, .driver = "pegc", .connector_type = GFX2_CONN_PC98_ANALOG },   /* 9821 PEGC 256 色 (H2)。9801 では probe が 0 */
    { .leave_on_switch = false, .v1 = &gfx_backend_pc98, .kind = GFX2_KIND_PC98, .sync = pc98_sync, .fixed_scan = true,
      .software_ops = &gfx2_v1_shim,  .driver = "pc98", .connector_type = GFX2_CONN_PC98_ANALOG,
      .apply_palette = planar_apply_palette, .display_per_plane = true, .start_selected_mode = pc98_start_selected_mode }    /* 9801 標準グラフィック (H1)。最後の受け皿 */
};

const struct gfx_provider *display_provider_for(const GfxBackend *be)
{
    for (u32 i = 0; be && i < sizeof(g_backend_list) / sizeof(g_backend_list[0]); i++)
        if (g_backend_list[i].v1 == be) return &g_backend_list[i];
    return NULL;
}

#include "gfx_selector_lifecycle.inc"

static int backend_pref;

int display_provider_preference(void) { return backend_pref; }
int gfx_get_backend_pref(void) { return backend_pref; }
int cirrus_probe_allowed(void)
{
    /* 明示時は 07EFh に出力しない。auto では NP21/W だけを探す。 */
    return backend_pref == GFX_PREF_CIRRUS || np2_detect();
}

void gfx_set_backend_pref(int pref)
{
    if (pref != GFX_PREF_PC98 && pref != GFX_PREF_PEGC &&
        pref != GFX_PREF_CIRRUS && pref != GFX_PREF_GEFORCE &&
        pref != GFX_PREF_TRIDENT)
        pref = GFX_PREF_AUTO;
    backend_pref = pref;
}

u32 display_provider_ledger(const GfxBackend *be)
{
    const struct gfx_provider *device = display_provider_for(be);
    return device ? device->kind : 0;
}

const struct gfx_provider *display_provider_by_kind(u32 kind)
{
    for (u32 i = 0; i < sizeof(g_backend_list) / sizeof(g_backend_list[0]); i++)
        if (g_backend_list[i].kind == kind) return &g_backend_list[i];
    return NULL;
}

/* Missing module stubs do not count as a Cirrus hardware probe. */
static int cirrus_probed;

int gfx_cirrus_probed(void)
{
    return cirrus_probed;
}

static int candidate_ready(u32 kind)
{
    if (kind == LEDGER_SF_PC98) return 1;
    if (kind == LEDGER_SF_TRIDENT)
        return trident_resources_get && trident_resources_get();
    return ledger_surface_find(kind, LEDGER_ROLE_DISPLAY) &&
           ledger_surface_find(kind, LEDGER_ROLE_CLIENT);
}

#pragma weak geforce_display_key
u32 display_provider_key(const GfxBackend *be)
{
    if (!be) return 0;
    if (be == &gfx_backend_pc98) return LEDGER_MAX_OWNERS;
    if (!candidate_ready(display_provider_ledger(be))) return 0;
    if (be == &gfx_backend_trident) return trident_display_key ? trident_display_key() : 0;
    if (be == &gfx_backend_geforce) return geforce_display_key ? geforce_display_key() : 0;
    return LEDGER_OWNER_GFX;
}

void display_provider_cancel(GfxBackend *be)
{
    if (be == &gfx_backend_trident && trident_cancel_surfaces)
        trident_cancel_surfaces();
}

int display_provider_initialized(GfxBackend *be)
{
    if (be == &gfx_backend_geforce) return be->query && be->query(NULL);
    return !be->probe || be->probe();
}

int display_provider_probe(GfxBackend *backend)
{
    if (backend == &gfx_backend_trident && backend->prepare) backend->prepare();
    if (!backend->modes || !backend->probe) return 0;
    if (backend == &gfx_backend_cirrus && backend->init) cirrus_probed = 1;
    return backend->probe();
}

int display_provider_register_selected(const struct gfx_provider *device)
{
    if (!device || !device->kind) return 0;
    int rc = gfx2_adapter_register(device, GFX2_AF_ACTIVE);
    static int enumerated;
    if (!rc && !enumerated) {
        enumerated = 1;
        for (u32 i = 0; i < sizeof(g_backend_list) / sizeof(g_backend_list[0]); i++) {
            const struct gfx_provider *other = &g_backend_list[i];
            GfxBackend *be = other->v1;
            if (!be || other == device || be == &gfx_backend_trident || be == &gfx_backend_geforce)
                continue;
            if (candidate_ready(other->kind) && be->modes && be->probe) (void)gfx2_adapter_register(other, 0);
        }
    }
    return rc == OS32_ERR_NOSYS ? 0 : rc;
}

int display_provider_select(int pref, int legacy200, GfxBackend *only, display_try_fn try_one)
{
    if (only) return try_one(only, legacy200);
    GfxBackend *want = pref == GFX_PREF_TRIDENT ? &gfx_backend_trident :
                       pref == GFX_PREF_GEFORCE ? &gfx_backend_geforce :
                       pref == GFX_PREF_CIRRUS ? &gfx_backend_cirrus :
                       pref == GFX_PREF_PEGC ? &gfx_backend_pegc : NULL;
    if (pref == GFX_PREF_AUTO) {
        GfxBackend *auto_list[] = {&gfx_backend_cirrus, &gfx_backend_pegc};
        for (u32 i = 0; i < 2; i++) {
            if (!auto_list[i]) continue;
            int rc = try_one(auto_list[i], legacy200);
            if (!rc || rc == OS32_ERR_BUSY) return rc;
        }
    } else if (want) {
        int rc = try_one(want, legacy200);
        if (!rc || rc == OS32_ERR_BUSY) return rc;
        if (pref == GFX_PREF_TRIDENT)
            kprintf(KLOG_ATTR, "[gfx] trident stage=select rc=%d -> pc98\n", rc);
    }
    return try_one(&gfx_backend_pc98, legacy200);
}

int display_provider_font_ready(void)
{
    return kcg_module_ready();
}

#pragma weak gf_display_owner_exit
void gfx_owner_exit(int id)
{
    if (gf_display_owner_exit) gf_display_owner_exit(id);
}

bool gfx_foreground_due(u32 now) { return geforce_fg_due(now); }
void gfx_foreground_poll(void) { geforce_foreground_poll(); }
