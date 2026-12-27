/* GFX3D_GEFORCE §4.7 */
#include "gf_v2.h"
#include "gf3d.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

struct texture_format {
    u16 code, swizzle;
};

static const struct texture_format formats[] = {
    [GFX2_FMT_A8]       = {0x01, 0x0203},
    [GFX2_FMT_L8]       = {0x01, 0xa9fc},
    [GFX2_FMT_ARGB1555] = {0x02, 0xaae4},
    [GFX2_FMT_ARGB4444] = {0x03, 0xaae4},
    [GFX2_FMT_RGB565]   = {0x04, 0xa9e4},
    [GFX2_FMT_XRGB8888] = {0x05, 0xa9e4},
    [GFX2_FMT_ARGB8888] = {0x05, 0xaae4},
    [GFX2_FMT_DXT1]     = {0x06, 0xaae4},
    [GFX2_FMT_DXT3]     = {0x07, 0xaae4},
    [GFX2_FMT_DXT5]     = {0x08, 0xaae4},
    [GFX2_FMT_AL88]     = {0x0b, 0xaafc},
    [GFX2_FMT_Z24S8]    = {0x15, 0xa900},
    [GFX2_FMT_Z16]      = {0x0b, 0xa900},
    [GFX2_FMT_GR16]     = {0x15, 0x290c},
    [GFX2_FMT_RGBA16F]  = {0x1a, 0xaae4},
    [GFX2_FMT_RGBA32F]  = {0x1b, 0xaae4},
    [GFX2_FMT_R32F]     = {0x1c, 0x09e4}
};

static int base_level(struct gf_v2 *g, const struct gfx2_surf *s,
                      const GFX2_3dTexture *t, u32 *pitch, u32 *linear)
{
    GFX2_3dRef ref = {.sid = t->sid};
    u32 off;
    return gf3d_level(g, s, &ref, &off, pitch, linear);
}

static bool clamp_wrap(u32 wrap)
{
    return wrap >= 2 && wrap <= 4;
}

int gf3d_texture_check(struct gf_v2 *g, const struct gfx2_ext *x,
                       const struct gfx2_3d_state *st, u32 unit, struct gf3d_need *need)
{
    const GFX2_3dTexture *t = st->tex[unit];
    const struct gfx2_surf *s = gfx2_ext_surf(x, t->sid);
    u32 pitch, linear;
    if (s->pool == GFX2_POOL_SYSMEM || s->samples > 1 ||
        s->fmt >= sizeof(formats) / sizeof(formats[0]) || !formats[s->fmt].code)
        return OS32_ERR_NOSYS;
    if (gf3d_float_color(s->fmt) && (t->min || t->mag)) return OS32_ERR_NOSYS;
    if ((t->flags & GFX2_TX_UNNORMALIZED) &&
        (s->shape != GFX2_SHAPE_2D || t->mip || !clamp_wrap(t->wrap_s) ||
         !clamp_wrap(t->wrap_t) || !clamp_wrap(t->wrap_r))) return OS32_ERR_NOSYS;
    if ((t->flags & GFX2_TX_KEY) && (unit || t->min || t->mag || t->mip))
        return OS32_ERR_NOSYS;
    if ((t->flags & GFX2_TX_COMPARE) && s->fmt != GFX2_FMT_Z16 && s->fmt != GFX2_FMT_Z24S8)
        return OS32_ERR_NOSYS;
    int rc = base_level(g, s, t, &pitch, &linear);
    if (rc) return rc;
    if (linear && s->shape == GFX2_SHAPE_CUBE) return OS32_ERR_NOSYS;
    need->words += 13;
    return 0;
}

static u32 texture_enable(const GFX2_3dTexture *t, u32 levels)
{
    u32 hi = 0, lo = 0;
    if (t->mip) {
        hi = (levels - 1) << 8;
        if (t->lod_max && hi > t->lod_max) hi = t->lod_max;
        lo = t->lod_min < hi ? t->lod_min : hi;
    }
    u32 aniso = t->aniso == 16 ? 7 : t->aniso / 2;
    return 0x80000000u | (lo << 19) | (hi << 7) | (aniso << 4);
}

int gf3d_texture(struct gf_v2 *g, const struct gfx2_ext *x,
                 const struct gfx2_3d_state *st, u32 unit, u32 dl)
{
    static const u32 compare[] = {0, 4, 2, 6, 1, 5, 3, 7};
    const GFX2_3dTexture *t = st->tex[unit];
    const struct gfx2_surf *s = gfx2_ext_surf(x, t->sid);
    u32 pitch, linear;
    if (base_level(g, s, t, &pitch, &linear)) return OS32_ERR_IO;

    bool volume = s->shape == GFX2_SHAPE_VOLUME;
    u32 dim = volume ? 0x30 : s->shape == GFX2_SHAPE_CUBE ? 0x24 : 0x20;
    u32 depth = volume ? s->d : 1;
    u32 code = formats[s->fmt].code;
    u32 wrap = (t->wrap_s + 1) | ((t->wrap_t + 1) << 8) | ((t->wrap_r + 1) << 16);
    if (t->flags & GFX2_TX_COMPARE) {
        code = s->fmt == GFX2_FMT_Z24S8 ? 0x10 : 0x12;
        wrap |= compare[t->cmp] << 28;
    }
    if (t->flags & GFX2_TX_SRGB) wrap |= 0x00700000;
    u32 fmt = (code << 8) | 0x8008 | dim | ((u32)s->levels << 16) |
              (linear ? 0x2000 : 0) | (t->flags & GFX2_TX_UNNORMALIZED ? 0x4000 : 0) |
              (s->pool == GFX2_POOL_VRAM ? 1 : 2);
    u32 filter = ((1 + t->min + 2 * t->mip) << 16) | ((1 + t->mag) << 24) |
                 0x2000 | (t->lod_bias & 0x1fff);
    GF3D_EMIT(g->ch, dl, 0x1840 + 4 * unit, depth << 20 | (linear ? pitch : 0));
    GF3D_EMIT(g->ch, dl, 0x1a00 + 32 * unit, s->gpu_off, fmt, wrap,
              texture_enable(t, s->levels), formats[s->fmt].swizzle, filter,
              (u32)s->w << 16 | s->h, t->border);
    GF3D_EMIT(g->ch, dl, 0x0b00 + 4 * unit, 0x00002dc4);
    return 0;
}

void gf3d_texture_caps(GFX2_Caps *o)
{
    o->max_tex_w = o->max_tex_h = 4096;
    o->max_aniso = 16;
}
