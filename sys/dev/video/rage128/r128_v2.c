#include "r128.h"
#include "../of_fb/index8_v2.h"

/* The read-only module table cannot embed the runtime address of the
 * resident backend. Enumeration needs its identity, hooks use the template. */
static int caps(void *ctx, GFX2_Caps *out)
{
    (void)ctx;
    return shim_caps(r128->backend, out);
}

static int enum_head(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    (void)ctx;
    return gfx2_display_enum_head(r128->backend, head, out);
}

static int enum_conn(void *ctx, u32 conn, GFX2_ConnectorInfo *out)
{
    (void)ctx;
    return gfx2_display_enum_conn(r128->backend, conn, out);
}

static int enum_mode(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    (void)ctx;
    return gfx2_display_enum_mode(r128->backend, head, fmt, i, out);
}

static int flip(void *ctx, u32 head, const struct gfx2_surf *s, u32 flags, u32 dl)
{
    (void)ctx;
    (void)dl;
    if (flags) return OS32_ERR_NOSYS;
    struct gfx2_adapter *a = adapter_for(r128->backend);
    if (!a || a->state != GFX2_AD_OK) return OS32_ERR_STALE;
    if (head || !s || s->adapter != a->index || s->state == GFX2_ST_LOST ||
        s->state == GFX2_ST_FREE || s->pool != GFX2_POOL_SYSMEM || !s->kva ||
        s->fmt != GFX2_FMT_INDEX8 || s->w != r128->of_width || s->h != r128->of_height ||
        s->pitch < s->w || s->h > s->bytes / s->pitch) return OS32_ERR_INVAL;
    r128_scan(s->kva, s->pitch);
    return 0;
}

static int mode_set(void *ctx, u32 head, u32 cm, const GFX2_ModeInfo *m,
                    const struct gfx2_surf *s)
{
    if (!m || cm != 1 || m->id != 1 || m->fmt != GFX2_FMT_INDEX8 ||
        m->w != r128->of_width || m->h != r128->of_height) return OS32_ERR_NOSYS;
    return flip(ctx, head, s, 0, 0);
}

static int stop(void *ctx) { (void)ctx; return 0; }

const GfxBackendV2 r128_v2 = {
    .abi = GFX_HAL2_ABI,
    .ctx = (void *)&r128_v1,
    .caps = caps,
    .check = gfx2_display_check,
    .heap_range = gfx2_display_heap_range,
    .alloc = shim_alloc,
    .release = gfx2_display_release,
    .kva = shim_kva,
    .gart_bind = gfx2_display_gart_bind,
    .gart_unbind = gfx2_display_gart_unbind,
    .emit = gfx2_display_emit,
    .readback = gfx2_display_readback,
    .kick = gfx2_display_kick,
    .fence_emit = shim_fence,
    .fence_state = gfx2_display_fence_state,
    .fence_wait = shim_fence,
    .enum_head = enum_head,
    .enum_conn = enum_conn,
    .enum_mode = enum_mode,
    .edid = gfx2_display_edid,
    .mode_set = mode_set,
    .flip = flip,
    .flip_done = shim_flip_done,
    .vblank_wait = gfx2_display_vblank_wait,
    .palette = r128_palette,
    .gamma = gfx2_display_gamma,
    .cursor_image = gfx2_display_cursor_image,
    .cursor_move = gfx2_display_cursor_move,
    .cursor_show = gfx2_display_cursor_show,
    .dpms = gfx2_display_dpms,
    .stop = stop,
};
