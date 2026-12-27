/* Fixed INDEX8 OF scanout. CPU rendering uses common sysmem surfaces. */
#include "sys/hal/gfx/v2/gfx2_v1_display.h"
#include "backend_of_fb.h"

extern int gfx_current_height;

/* Native backends carry their v1 backend as context. */
static struct gfx2_adapter *adapter_for(void *c)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (a && a->v1 == c) return a;
    }
    return 0;
}

static int shim_caps(void *c, GFX2_Caps *out)
{
    int rc = gfx2_caps_from_v1(adapter_for(c), out);
    out->fmt_surface = out->fmt_render2d = out->fmt_src_stretch =
        out->fmt_scanout = 1u << GFX2_FMT_INDEX8;
    out->palette_entries = 0;
    /* modes[0] is the full screen; the selected mode may be smaller. */
    const GfxMode *full = &gfx_backend_of_fb.modes[0];
    out->max_w = full->width;
    out->max_h = full->height;
    out->max_pitch = out->max_w * sizeof(u32);
    return rc;
}

/* No surface pointer survives a call: core owns scan references, detach and
 * LOST. v1_shim discards s at mode_set and needs a page_flip hook, so it
 * cannot connect an ordinary sysmem scanout (design N6). */
static int surface_check(void *c, u32 head, const struct gfx2_surf *s, const GfxMode *m)
{
    struct gfx2_adapter *a = adapter_for(c);
    if (!a || a->state != GFX2_AD_OK || !of_fb_ready()) return OS32_ERR_STALE;
    if (head || !s || !m || s->adapter != a->index ||
        s->state == GFX2_ST_LOST || s->state == GFX2_ST_FREE ||
        s->pool != GFX2_POOL_SYSMEM || !s->kva ||
        s->fmt != GFX2_FMT_INDEX8 || s->w != m->width || s->h != m->height)
        return OS32_ERR_INVAL;
    return 0;
}
static int shim_mode_set(void *c, u32 head, u32 cm,
                         const GFX2_ModeInfo *m, const struct gfx2_surf *s)
{
    const GfxBackend *be = c;
    if (!m || cm != 1 || m->fmt != GFX2_FMT_INDEX8 || m->id - 1u >= be->mode_count)
        return OS32_ERR_NOSYS;
    const GfxMode *next = &be->modes[m->id - 1];
    if (m->w != next->width || m->h != next->height) return OS32_ERR_NOSYS;
    int rc = surface_check(c, head, s, next);
    if (rc) return rc;
    of_fb_select(next);
    gfx_current_height = next->height;
    return of_fb_replace(s->kva, s->pitch, s->bytes);
}
static int shim_flip(void *c, u32 head, const struct gfx2_surf *s, u32 flags, u32 dl)
{
    (void)dl;
    if (flags) return OS32_ERR_NOSYS;
    int rc = surface_check(c, head, s, gfx_backend_mode(c));
    if (rc) return rc;
    return of_fb_replace(s->kva, s->pitch, s->bytes);
}

static int shim_alloc(void *c, struct gfx2_surf *s)
{
    (void)c;
    (void)s;
    return OS32_ERR_NOSYS;
}

static int shim_kva(void *c, const struct gfx2_surf *s, u8 **va)
{
    (void)c;
    (void)s;
    (void)va;
    return OS32_ERR_NOSYS;
}

static int shim_fence(void *c, u32 fence, u32 dl)
{
    (void)c;
    (void)fence;
    (void)dl;
    return OS32_ERR_NOSYS;
}

static int shim_flip_done(void *c, u32 head, u32 *retired)
{
    (void)c;
    if (head) return OS32_ERR_INVAL;
    *retired = 1;
    return 0;
}

static int shim_stop(void *c)
{
    (void)c;
    of_fb_unbind();
    return 0;
}

const GfxBackendV2 of_fb_v2 = {
    .abi = GFX_HAL2_ABI,
    .ctx = &gfx_backend_of_fb,
    .caps = shim_caps,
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
    .enum_head = gfx2_display_enum_head,
    .enum_conn = gfx2_display_enum_conn,
    .enum_mode = gfx2_display_enum_mode,
    .edid = gfx2_display_edid,
    .mode_set = shim_mode_set,
    .flip = shim_flip,
    .flip_done = shim_flip_done,
    .vblank_wait = gfx2_display_vblank_wait,
    .palette = of_fb_apply_palette,
    .gamma = gfx2_display_gamma,
    .cursor_image = gfx2_display_cursor_image,
    .cursor_move = gfx2_display_cursor_move,
    .cursor_show = gfx2_display_cursor_show,
    .dpms = gfx2_display_dpms,
    .stop = shim_stop,
};

