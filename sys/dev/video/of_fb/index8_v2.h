#include "sys/hal/gfx/v2/gfx2_v1_display.h"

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
    /* modes[0] is the full screen; the selected mode may be smaller. */
    const GfxMode *full = ((GfxBackend *)c)->modes;
    out->max_w = full->width;
    out->max_h = full->height;
    out->max_pitch = out->max_w * sizeof(u32);
    return rc;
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
