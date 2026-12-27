/* GFX3D_RECORDS §5.1, RAGE128_HW2 §7.5 */
#include "r128_send.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

static bool has_alpha(const struct gfx2_ext *x, const struct gfx2_3d_state *st)
{
    u32 fmt = gfx2_ext_surf(x, st->target->color[0].sid)->fmt;
    return fmt == GFX2_FMT_ARGB1555 || fmt == GFX2_FMT_ARGB8888;
}

/* α の無い描き先の α は 1。係数 6 = 先の α、7 = 1 - 先の α、10 = 飽和。 */
static u32 factor(u32 f, bool alpha)
{
    return alpha || (f != 6 && f != 7 && f != 10) ? f : f == 6;
}

int r128_3d_state_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st)
{
    const GFX2_3dRaster *r = st->raster;
    const GFX2_3dDepthStencil *d = st->depth;
    const GFX2_3dBlend *b = st->blend;
    if (r && (r->flags & ~(GFX2_RS_FLAT | GFX2_RS_FRONT_CCW | GFX2_RS_SCISSOR |
                           GFX2_RS_FOG | GFX2_RS_SPECULAR | GFX2_RS_STIPPLE) ||
              r->fill_front || r->fill_back || r->clip_planes || r->sample_off || r->sprite ||
              (r->line_width && r->line_width != 8) ||
              (r->flags & (GFX2_RS_FLAT | GFX2_RS_SPECULAR)) == (GFX2_RS_FLAT | GFX2_RS_SPECULAR) ||
              (r->point_size && r->point_size != 0x3f800000))) return OS32_ERR_NOSYS;
    if (d && (d->flags & (8 | 16) || d->front.fail > 5 ||
              d->front.zpass > 5 || d->front.zfail > 5)) return OS32_ERR_NOSYS;
    if (b && (b->flags & 4 || b->src_rgb != b->src_a || b->dst_rgb != b->dst_a ||
              b->src_rgb > 10 || b->dst_rgb > 10 || b->eq_rgb != b->eq_a ||
              (b->dst_rgb == 10 && has_alpha(x, st)) ||
              (b->eq_rgb && b->eq_rgb != 3))) return OS32_ERR_NOSYS;
    return 0;
}

static u32 color_mask(u32 fmt, u32 off)
{
    u32 type = r128_datatype(fmt);
    bool alpha = fmt == GFX2_FMT_ARGB1555 || fmt == GFX2_FMT_ARGB8888;
    u32 mask = 0;
    if (!(off & 1)) mask |= type == 4 ? 0xf800 : type == 3 ? 0x7c00 : 0xff0000;
    if (!(off & 2)) mask |= type == 4 ? 0x07e0 : type == 3 ? 0x03e0 : 0xff00;
    if (!(off & 4)) mask |= type == 6 ? 0xff : 0x1f;
    if (alpha && !(off & 8)) mask |= type == 6 ? 0xff000000 : 0x8000;
    return mask;
}

static u32 texture_key(u32 fmt, u32 key)
{
    u32 r = key >> 16 & 255, g = key >> 8 & 255, b = key & 255;
    switch (fmt) {
    case GFX2_FMT_RGB565: return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3);
    case GFX2_FMT_XRGB1555:
    case GFX2_FMT_ARGB1555: return (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
    case GFX2_FMT_ARGB4444: return (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4);
    case GFX2_FMT_L8: return b;
    default: return key;
    }
}

static u32 key_mask(u32 fmt)
{
    return fmt == GFX2_FMT_RGB565 ? 0xffff : fmt == GFX2_FMT_ARGB4444 ? 0x0fff :
           fmt == GFX2_FMT_L8 ? 0xff :
           fmt == GFX2_FMT_XRGB1555 || fmt == GFX2_FMT_ARGB1555 ? 0x7fff : 0xffffff;
}

static u32 lod_bias(long bias)
{
    if (bias < 0) return 0x7f;
    if (bias < 64) return 0x3f;
    if (bias < 128) return 0;
    return bias < 256 ? 0xc0 : 0x80;
}

int r128_3d_state(const struct gfx2_ext *x, const struct gfx2_3d_state *st)
{
    static const u8 compare[] = {0, 1, 3, 2, 5, 6, 4, 7};
    static const GFX2_3dRaster raster;
    static const GFX2_3dDepthStencil depth;
    static const GFX2_3dBlend blend;
    const GFX2_3dRaster *r = st->raster ? st->raster : &raster;
    const GFX2_3dDepthStencil *d = st->depth ? st->depth : &depth;
    const GFX2_3dBlend *b = st->blend ? st->blend : &blend;
    const GFX2_3dStencil *f = &d->front;
    const GFX2_3dTexture *t = st->tex[0];
    const struct gfx2_surf *z = gfx2_ext_surf(x, st->target->depth.sid);
    const struct gfx2_surf *color = gfx2_ext_surf(x, st->target->color[0].sid);
    bool z24 = z && z->fmt == GFX2_FMT_Z24S8;
    bool test = z && (d->flags & GFX2_DS_TEST);
    bool stencil = z24 && (d->flags & 4);
    bool mix = (b->flags & 2) && !(b->flags & 0x100);
    bool alpha = b->flags & GFX2_BL_ALPHA_TEST, dst = has_alpha(x, st);
    bool key = t && (t->flags & GFX2_TX_KEY);
    u32 *p = r128_words;
    r128_pkt0(p++, 0x1c90, 8);
    *p++ = z ? z->gpu_off : 0;
    *p++ = z ? 0x10000 | (z->pitch / (z24 ? 32 : 16)) : 0;
    *p++ = (z24 ? 2 : 0) | (test ? compare[d->zfunc] : 7) << 4 |
           (stencil ? compare[f->func] << 12 | f->fail << 16 |
                      f->zpass << 20 | f->zfail << 24 : 7 << 12);
    *p++ = lod_bias(t ? t->lod_bias : 0) << 24 | 0x00800000 |
           (test ? d->flags & 3 : 0) | (stencil ? 8 : 0) |
           (t ? 0x10 : 0) | (st->tex[1] ? 0x20 : 0) |
           (r->flags & GFX2_RS_FOG ? 0x80 : 0) | (b->flags & 8 ? 0x100 : 0) |
           (mix ? 0x200 : 0) | (alpha ? 0x400 : 0) |
           (r->flags & GFX2_RS_SPECULAR ? 0x800 : 0) | (key ? 0x1000 : 0);
    *p++ = b->aref | 0x600 | (b->eq_rgb == 3 ? 0x2000 : 0) |
           (mix ? factor(b->src_rgb, dst) << 16 | factor(b->dst_rgb, dst) << 20 : 1 << 16) |
           (alpha ? compare[b->afunc] : 7) << 24;
    *p++ = key ? texture_key(gfx2_ext_surf(x, t->sid)->fmt, t->key) : 0;
    *p++ = key ? key_mask(gfx2_ext_surf(x, t->sid)->fmt) : ~0u;
    *p++ = r->fog_color;
    *p++ = 0x400e3ef1; /* type 1: 1bc4, 071c */
    *p++ = 0x000f4020;
    *p++ = 0x4380 | !!(r->flags & GFX2_RS_FRONT_CCW) | (r->cull & 2 ? 0 : 6) |
           (r->cull & 1 ? 0 : 0x18) | (r->flags & GFX2_RS_FLAT ? 0x20 : 0x40);
    r128_pkt0(p++, 0x1d40, 2);
    *p++ = stencil ? f->ref | f->mask << 16 | f->wmask << 24 : 0xffff0000;
    *p++ = color_mask(color->fmt, b->mask_off);
    r128_put(&p, 0x1bcc, 0);
    if (r->flags & GFX2_RS_STIPPLE) {
        r128_pkt0(p++, 0x1480, 32);
        for (u32 i = 0; i < 32; i++) *p++ = r->stipple[i];
    }
    return r128_send(r128_words, p - r128_words);
}
