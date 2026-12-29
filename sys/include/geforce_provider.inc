static GfxSyncCtx *geforce_sync[2];

static int geforce_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    return gfx_backend_geforce.native_ops->palette(provider, first, count, rgb);
}

#pragma weak geforce_display_key
static u32 geforce_key(void)
{
    return display_surfaces_ready(LEDGER_SF_GEFORCE) && geforce_display_key ?
           geforce_display_key() : 0;
}

#define GEFORCE_PROVIDER_ROW(load_fn) \
    { .leave_on_switch = false, .v1 = &gfx_backend_geforce, .kind = LEDGER_SF_GEFORCE, .sync = geforce_sync, .scan_pool = GFX2_POOL_VRAM, \
      .client_before_init = true, .init_by_query = true, \
      .key = geforce_key, .load = load_fn, \
      .ext2d_hw = (1u << GFX2_EXT_MASKED_ROP) | (1u << GFX2_EXT_COMPOSITE), \
      .software_ops = &gfx2_v1_shim, .apply_palette = geforce_session_palette, .driver = "geforce", .connector_type = GFX2_CONN_VGA, \
      .shutdown_on_switch = true, .stop_before_detach = true }
