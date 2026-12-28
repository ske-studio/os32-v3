/* PC-98 display devices and hardware-specific reservation keys. */
#include "gfx_config.h"
#include "os32_gfx2.h"
#include "sys/dev/video/trident/trident_display.h"
#include "sys/dev/video/cirrus/cirrus_display.h"
#include "sys/dev/char/np2sysp.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "sys/platform/pc98/video/hal_emu.h"
#include "sys/platform/pc98/video/planar_native.h"
#include "display_provider.h"
#include "gfx_lifecycle.h"
#include "geforce_contract.h"
#include "kcg_contract.h"
#include "os32_kapi_shared.h"
#include "pgalloc.h"      /* LEDGER_SF_* */
#include "kprintf.h"

#include "sys/hal/gfx/v2/gfx2_int.h"
static GfxSyncCtx *pc98_sync[2];
static GfxSyncCtx *pegc_sync[2];
static GfxSyncCtx *cirrus_sync[2];
static GfxSyncCtx *geforce_sync[2];
static GfxSyncCtx *trident_sync[2];
static GfxSyncCtx *hal_emu_sync[2];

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

static int hal_emu_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    return gfx_backend_hal_emu.native_ops->palette(provider, first, count, rgb);
}

static u32 pc98_key(void) { return LEDGER_MAX_OWNERS; }

static u32 trident_key(void)
{
    return trident_resources_get && trident_resources_get() && trident_display_key ?
           trident_display_key() : 0;
}

static void trident_cancel(void)
{
    if (trident_cancel_surfaces) (void)trident_cancel_surfaces();
}

#pragma weak geforce_display_key
static u32 geforce_key(void)
{
    return display_surfaces_ready(LEDGER_SF_GEFORCE) && geforce_display_key ?
           geforce_display_key() : 0;
}

static const struct gfx_provider providers[] = {
    { .leave_on_switch = true, .v1 = &gfx_backend_trident, .kind = LEDGER_SF_TRIDENT, .sync = trident_sync, .fixed_scan = true,
      .ver_name = "Trident", .client_before_init = true, .key = trident_key,
      .cancel = trident_cancel, .load = trident_module_load,
      .native_hw = GFX2_CAP2D(GFX2_OP_FILL) | GFX2_CAP2D(GFX2_OP_COPY) | GFX2_CAP2D(GFX2_OP_LINE),
      .software_ops = &gfx2_v1_shim, .apply_palette = trident_session_palette,
      .driver = "trident", .connector_type = GFX2_CONN_VGA,
      .overlay_fmt = 1u << 1, .overlay_filter = 1u << 1, /* YUY2, nearest */
      .shim_scanout_formats = (1UL << GFX2_FMT_INDEX8) | (1UL << GFX2_FMT_RGB565) | (1UL << GFX2_FMT_XRGB8888) },
    { .v1 = &gfx_backend_hal_emu, .kind = LEDGER_SF_HAL_EMU, .sync = hal_emu_sync, .scan_pool = GFX2_POOL_VRAM,
      .ver_name = "hal-emu",
      .overlay_fmt = (1u << 1) | (1u << 2) | (1u << 5), .overlay_filter = (1u << 1) | (1u << 2),
      .software_ops = &gfx2_v1_shim, .apply_palette = hal_emu_session_palette,
      .driver = "hal_emu", .connector_type = GFX2_CONN_VGA },   /* NP21/W の仮想装置 */
    { .leave_on_switch = false, .v1 = &gfx_backend_cirrus, .kind = LEDGER_SF_CIRRUS, .sync = cirrus_sync, .fixed_scan = true,
      .ver_name = "Cirrus", .auto_probe = true, .load = cirrus_module_load,
      .native_hw = GFX2_CAP2D(GFX2_OP_FILL) | GFX2_CAP2D(GFX2_OP_COPY),
      .software_ops = &gfx2_v1_shim, .apply_palette = cirrus_session_palette, .driver = "cirrus", .connector_type = GFX2_CONN_VGA }, /* Cirrus GD54xx アクセラレータ (H3)。ID 5Bh のみ */
    { .leave_on_switch = false, .v1 = &gfx_backend_geforce, .kind = LEDGER_SF_GEFORCE, .sync = geforce_sync, .scan_pool = GFX2_POOL_VRAM,
      .ver_name = "GeForce", .client_before_init = true, .init_by_query = true,
      .key = geforce_key, .load = geforce_module_load,
      .ext2d_hw = (1u << GFX2_EXT_MASKED_ROP) | (1u << GFX2_EXT_COMPOSITE),
      .software_ops = &gfx2_v1_shim, .apply_palette = geforce_session_palette, .driver = "geforce", .connector_type = GFX2_CONN_VGA,
      .shutdown_on_switch = true, .stop_before_detach = true },
    { .leave_on_switch = false, .v1 = &gfx_backend_pegc, .kind = LEDGER_SF_PEGC, .sync = pegc_sync, .fixed_scan = true,
      .ver_name = "PEGC", .auto_probe = true,
      .apply_palette = pegc_session_palette, .driver = "pegc", .connector_type = GFX2_CONN_PC98_ANALOG },   /* 9821 PEGC 256 色 (H2)。9801 では probe が 0 */
    { .leave_on_switch = false, .v1 = DISPLAY_FALLBACK_BACKEND, .kind = LEDGER_SF_PC98, .sync = pc98_sync, .fixed_scan = true,
      .ver_name = "98", .bundle_role = LEDGER_ROLE_DISPLAY, .key = pc98_key,
      .software_ops = &gfx2_v1_shim,  .driver = "pc98", .connector_type = GFX2_CONN_PC98_ANALOG,
      .apply_palette = planar_apply_palette, .display_per_plane = true, .start_selected_mode = pc98_start_selected_mode }    /* 9801 標準グラフィック (H1)。最後の受け皿 */
};
const struct gfx_provider *const display_table = providers;
const u32 display_table_count = sizeof(providers) / sizeof(providers[0]);

#include "gfx_selector_lifecycle.inc"

/* Missing module stubs do not count as a Cirrus hardware probe. */
static int cirrus_probed;

int gfx_cirrus_probed(void)
{
    return cirrus_probed;
}

int cirrus_probe_allowed(void)
{
    /* 明示時は 07EFh に出力しない。auto では NP21/W だけを探す。 */
    cirrus_probed = 1;
    return display_provider_preference() == LEDGER_SF_CIRRUS || np2_detect();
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
