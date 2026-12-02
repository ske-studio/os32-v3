/* HAL_V2_DESIGN P1: PEGC has CPU rendering and a SHADOW scanout. */
#include "sys/platform/pc98/video/pegc_kind.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "sys/hal/gfx/v2/gfx2_v1_display.h"
#include "pegc.h"

static int pegc2_caps(void *c, GFX2_Caps *out)
{
    (void)c;
    *out = (GFX2_Caps){0};
    const u32 formats = (1u << GFX2_FMT_INDEX8) | (1u << GFX2_FMT_RGB565) |
                        (1u << GFX2_FMT_XRGB8888) | (1u << GFX2_FMT_ARGB8888);
    const u32 ops = ((1u << (GFX2_OP_MAX + 1)) - 1u) & ~1u;
    out->size = sizeof(*out);
    out->backend_kind = GFX2_KIND_PEGC;
    out->caps2d_sw = ops;
    out->exact = ops & ~(GFX2_CAP2D(GFX2_OP_STRETCH) | GFX2_CAP2D(GFX2_OP_ALPHA));
    out->fmt_surface = out->fmt_render2d = out->fmt_src_stretch = formats;
    out->fmt_scanout = 1u << GFX2_FMT_INDEX8;
    out->max_w = PEGC_WIDTH;
    out->max_h = PEGC_HEIGHT_480;
    out->max_pitch = PEGC_WIDTH * sizeof(u32);
    out->pitch_align = out->offset_align = out->scanout_align = sizeof(u32);
    out->max_cmds = GFX2_MAX_CMDS;
    out->heads = out->connectors = 1;
    out->palette_entries = GFX_PAL_ENTRIES(GFX_FMT_PACKED8_BPP);
    return 0;
}

static int pegc2_mode_set(void *c, u32 head, u32 cm,
                         const GFX2_ModeInfo *m, const struct gfx2_surf *s)
{
    GfxBackend *v1 = c;
    (void)cm;
    (void)s;
    return head || !v1->set_mode ? OS32_ERR_NOSYS : v1->set_mode(m->id);
}

static int pegc2_flip(void *c, u32 head, const struct gfx2_surf *s, u32 flags, u32 dl)
{
    GfxBackend *v1 = c;
    if (!v1->page_flip) return OS32_ERR_NOSYS;
    const struct GfxScanout scan = {
        .reservation_id = s->priv[0], .offset = s->gpu_off, .bytes = s->bytes,
        .pitch = s->pitch, .width = s->w, .height = s->h, .format = s->fmt,
    };
    return v1->page_flip(head, &scan, !!(flags & GFX2_FLIP_VBLANK), dl);
}

static int pegc2_palette(void *c, u32 first, u32 count, const u32 *xrgb)
{
    GfxBackend *v1 = c;
    enum { PALETTE_ENTRIES = 256, RGB_COMPONENTS = 3 };
    u8 rgb[PALETTE_ENTRIES * RGB_COMPONENTS];
    if (!v1->set_palette) return OS32_ERR_NOSYS;
    /* v1 components are 0..15; its backend expands them by 17. */
    for (u32 i = 0; i < count; ++i) {
        rgb[3 * i] = (xrgb[i] >> 20) & 15;
        rgb[3 * i + 1] = (xrgb[i] >> 12) & 15;
        rgb[3 * i + 2] = (xrgb[i] >> 4) & 15;
    }
    v1->set_palette(first, count, rgb);
    return 0;
}

static int pegc2_alloc(void *c, struct gfx2_surf *s)
{
    (void)c;
    (void)s;
    return OS32_ERR_NOSPC;
}

static int pegc2_kva(void *c, const struct gfx2_surf *s, u8 **va)
{
    (void)c;
    if (!s->kva) return OS32_ERR_NOSYS;
    *va = s->kva;
    return 0;
}

static int pegc2_fence(void *c, u32 fence, u32 dl)
{
    (void)c;
    (void)fence;
    (void)dl;
    return 0;
}

static int pegc2_flip_done(void *c, u32 head, u32 *retired)
{
    (void)c;
    (void)head;
    (void)retired;
    return OS32_ERR_NOSYS;
}

static int pegc2_stop(void *c)
{
    (void)c;
    return 0;
}

const GfxBackendV2 pegc_backend_v2 = {
    .abi = GFX_HAL2_ABI,
    .ctx = &gfx_backend_pegc,
    .caps = pegc2_caps,
    .check = gfx2_display_check,
    .heap_range = gfx2_display_heap_range,
    .alloc = pegc2_alloc,
    .release = gfx2_display_release,
    .kva = pegc2_kva,
    .gart_bind = gfx2_display_gart_bind,
    .gart_unbind = gfx2_display_gart_unbind,
    .emit = gfx2_display_emit,
    .readback = gfx2_display_readback,
    .kick = gfx2_display_kick,
    .fence_emit = pegc2_fence,
    .fence_state = gfx2_display_fence_state,
    .fence_wait = pegc2_fence,
    .enum_head = gfx2_display_enum_head,
    .enum_conn = gfx2_display_enum_conn,
    .enum_mode = gfx2_display_enum_mode,
    .edid = gfx2_display_edid,
    .mode_set = pegc2_mode_set,
    .flip = pegc2_flip,
    .flip_done = pegc2_flip_done,
    .vblank_wait = gfx2_display_vblank_wait,
    .palette = pegc2_palette,
    .gamma = gfx2_display_gamma,
    .cursor_image = gfx2_display_cursor_image,
    .cursor_move = gfx2_display_cursor_move,
    .cursor_show = gfx2_display_cursor_show,
    .dpms = gfx2_display_dpms,
    .stop = pegc2_stop,
};

