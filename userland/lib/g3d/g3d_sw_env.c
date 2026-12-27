#include "g3d_int.h"

static int blending(const GFX2_3dBlend *b)
{
    return (b->flags & 0x102) == 2;
}

int g3d_sw_combine(G3D *d)
{
    if ((d->sw.need & 3) || (d->bl.flags & GFX2_BL_ALPHA_TEST) ||
        (d->rs.flags & (GFX2_RS_SPECULAR | GFX2_RS_FOG | GFX2_RS_STIPPLE)))
        d->sw.need |= 4;
    if (blending(&d->bl) || (d->bl.mask_off & 7)) d->sw.need |= 8;
    return 0;
}

static u32 mul8(u32 a, u32 b)
{
    u32 t = a*b + 128;
    return (t + (t >> 8)) >> 8;
}

static u32 sat(u32 v) { return v > 255 ? 255 : v; }

static u32 env(const GFX2_3dTexture *t, u32 color, u32 tex)
{
    if (t->env == 1) return tex;
    u32 a = tex >> 24;
    u32 out = (t->env == 2 ? color >> 24 : mul8(color >> 24, a)) << 24;
    for (int k = 0; k < 24; k += 8) {
        u32 c = (color >> k) & 255, v = (tex >> k) & 255;
        switch (t->env) {
        case 2: c = mul8(c, 255-a) + mul8(v, a); break;
        case 3: c = mul8(c, 255-v) + mul8((t->env_color >> k) & 255, v); break;
        case 4: c = sat(c+v); break;
        default: c = mul8(c, v); break;
        }
        out |= c << k;
    }
    return out;
}

void g3d_sw_combine_span(G3D *d, const struct g3d_span *r)
{
    struct g3d_sw *s = &d->sw;
    u32 flags = d->rs.flags, pattern = d->rs.stipple[r->y & 31];
    int key = (s->need & 1) && (d->tx[0].flags & GFX2_TX_KEY);
    for (int i = 0; i < r->n; ++i) {
        if (((flags & GFX2_RS_STIPPLE) && !(pattern & (0x80000000u >> ((r->x0+i) & 31)))) ||
            (key && !((s->tex[0][i] ^ d->tx[0].key) & 0xffffff))) {
            s->kill[i] = 1;
            continue;
        }
        u32 color = s->col[i];
        for (int u = 0; u < 2; ++u)
            if (s->need & (1u << u)) color = env(&d->tx[u], color, s->tex[u][i]);
        if (flags & (GFX2_RS_SPECULAR | GFX2_RS_FOG)) {
            u32 sp = s->spc[i], f = sp >> 24, out = color & 0xff000000;
            for (int k = 0; k < 24; k += 8) {
                u32 c = (color >> k) & 255;
                if (flags & GFX2_RS_SPECULAR) c = sat(c + ((sp >> k) & 255));
                if (flags & GFX2_RS_FOG)
                    c = mul8(c, f) + mul8((d->rs.fog_color >> k) & 255, 255-f);
                out |= c << k;
            }
            color = out;
        }
        u32 a = color >> 24, ref = d->bl.aref;
        if ((d->bl.flags & GFX2_BL_ALPHA_TEST) &&
            !(d->bl.afunc & (a < ref ? 1 : a == ref ? 2 : 4))) s->kill[i] = 1;
        s->col[i] = color;
    }
}

static u32 fixed_factor(u32 mode, u32 alpha)
{
    switch (mode) {
    case 1: case 6: return 255;
    case 4: return alpha;
    case 5: return 255-alpha;
    default: return 0;
    }
}

static inline u32 factor(u32 mode, u32 src, u32 dst, u32 fixed)
{
    switch (mode) {
    case 2: return src;
    case 3: return 255-src;
    case 8: return dst;
    case 9: return 255-dst;
    default: return fixed;
    }
}

static u32 destination(const unsigned char *row, int x, u32 fmt)
{
    if (fmt != GFX2_FMT_RGB565) return g3d_le32(((const u32 *)row)[x]) | 0xff000000;
    u32 v = g3d_le16(((const unsigned short *)row)[x]), g = (v >> 5) & 63;
    return 0xff000000 | (g3d_expand5(v >> 11) << 16) |
           (((g << 2) | (g >> 4)) << 8) | g3d_expand5(v);
}

void g3d_sw_blend_span(G3D *d, const struct g3d_span *r)
{
    const GFX2_3dBlend *b = &d->bl;
    struct g3d_sw *s = &d->sw;
    const unsigned char *row = s->color + r->y*s->pitch;
    u32 mask = b->mask_off;
    u32 keep = ((mask & 1) ? 0xff0000 : 0) | ((mask & 2) ? 0xff00 : 0) |
               ((mask & 4) ? 255 : 0);
    for (int i = 0; i < r->n; ++i) {
        if (s->kill[i]) continue;
        u32 src = s->col[i], dst = destination(row, r->x0+i, d->fmt), out = src;
        if (blending(b)) {
            u32 fs = fixed_factor(b->src_rgb, src >> 24);
            u32 fd = fixed_factor(b->dst_rgb, src >> 24);
            out = 0;
            for (int k = 0; k < 24; k += 8) {
                u32 a = (src >> k) & 255, c = (dst >> k) & 255;
                u32 x = mul8(a, factor(b->src_rgb, a, c, fs));
                u32 y = mul8(c, factor(b->dst_rgb, a, c, fd));
                out |= (b->eq_rgb == 3 ? (x > y ? x-y : 0) : sat(x+y)) << k;
            }
        }
        s->col[i] = (out & ~keep) | (dst & keep);
    }
}
