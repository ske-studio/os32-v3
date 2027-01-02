/* GFX3D_GEFORCE §4.6 */
#include "gf_v2.h"
#include "gf3d.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

/* The chip judges the winding as seen on screen (y down). Verify with X1a, cull = 2. */
#define GF3D_FRONT_SCREEN_CW  0x0900
#define GF3D_FRONT_SCREEN_CCW 0x0901

int gf3d_state_check(struct gf_v2 *g, const struct gfx2_ext *x,
                     const struct gfx2_3d_state *st, struct gf3d_need *need)
{
    if (st->blend && (st->blend->flags & 2) && st->target->ncolor &&
        gf3d_float_color(gfx2_ext_surf(x, st->target->color[0].sid)->fmt))
        return OS32_ERR_NOSYS;
    need->words += 80;
    return 0;
}

static u32 factor(u32 v)
{
    if (v < 2) return v;
    return v <= 10 ? 0x0300 + v - 2 : 0x8001 + v - 11;
}

static int blend(struct gf_v2 *g, const GFX2_3dBlend *b, u32 dl)
{
    static const u32 eq[] = {0x8006, 0x8007, 0x8008, 0x800a, 0x800b};
    u32 flags = b->flags, mask = ~b->mask_off;
    u32 enabled = (flags & 6) == 2 ? ~(flags >> 8) & 15 : 0;
    if (flags & 4) GF3D_EMIT(g->ch, dl, 0x0374, 1, 0x1500 + b->logic);
    else GF3D_EMIT(g->ch, dl, 0x0374, 0);
    /* MRT packs each RGBA nibble with alpha in the low bit. */
    GF3D_BATCH(g->ch, dl,
        GF3D_PACKET(0x0300, !!(flags & 8)),
        GF3D_PACKET(0x036c, enabled & 14, ((mask & 0x7770) << 1) | ((mask & 0x8880) >> 3)));
    if (enabled) {
        GF3D_EMIT(g->ch, dl, 0x0310, enabled & 1, factor(b->src_a) << 16 | factor(b->src_rgb),
                  factor(b->dst_a) << 16 | factor(b->dst_rgb));
        GF3D_EMIT(g->ch, dl, 0x0320, eq[b->eq_a] << 16 | eq[b->eq_rgb]);
    } else GF3D_EMIT(g->ch, dl, 0x0310, 0);
    GF3D_BATCH(g->ch, dl,
        GF3D_PACKET(0x031c, b->color),
        GF3D_PACKET(0x0324, ((mask & 8) << 21) | ((mask & 1) << 16) |
                    ((mask & 2) << 7) | ((mask & 4) >> 2)),
        GF3D_PACKET(0x0304, flags & 1, 0x0200 + b->afunc, b->aref));
    return 0;
}

static int stencil(struct gf_v2 *g, u16 method, const GFX2_3dStencil *s, u32 dl)
{
    static const u32 op[] = {0x1e00, 0, 0x1e01, 0x1e02, 0x1e03, 0x150a, 0x8507, 0x8508};
    GF3D_EMIT(g->ch, dl, method, 1, s->wmask, 0x0200 + s->func, s->ref, s->mask,
              op[s->fail], op[s->zfail], op[s->zpass]);
    return 0;
}

int gf3d_state(struct gf_v2 *g, const struct gfx2_ext *x,
               const struct gfx2_3d_state *st, u32 dl)
{
    static const GFX2_3dBlend default_blend;
    static const GFX2_3dDepthStencil default_depth;
    static const GFX2_3dRaster default_raster;
    const GFX2_3dDepthStencil *d = st->depth ? st->depth : &default_depth;
    const GFX2_3dRaster *r = st->raster ? st->raster : &default_raster;
    u32 f = r->flags;
    int rc = blend(g, st->blend ? st->blend : &default_blend, dl);
    if (rc) return rc;
    GF3D_BATCH(g->ch, dl,
        GF3D_PACKET(0x0a6c, 0x0200 + d->zfunc, !!(d->flags & 2), d->flags & 1),
        GF3D_PACKET(0x0380, !!(d->flags & 16), d->bounds_min, d->bounds_max));
    if (d->flags & 4) {
        rc = stencil(g, 0x0328, &d->front, dl);
        if (rc) return rc;
    } else GF3D_EMIT(g->ch, dl, 0x0328, 0, 0xff);
    if ((d->flags & 12) == 12) {
        rc = stencil(g, 0x0348, &d->back, dl);
        if (rc) return rc;
    } else GF3D_EMIT(g->ch, dl, 0x0348, 0);

    GF3D_BATCH(g->ch, dl,
        GF3D_PACKET(0x0368, f & GFX2_RS_FLAT ? 0x1d00 : 0x1d01),
        GF3D_PACKET(0x1828, 0x1b02 - r->fill_front, 0x1b02 - r->fill_back,
                    r->cull == 1 ? 0x0404 : r->cull == 3 ? 0x0408 : 0x0405,
                    f & GFX2_RS_FRONT_CCW ? GF3D_FRONT_SCREEN_CCW : GF3D_FRONT_SCREEN_CW,
                    !!(f & GFX2_RS_POLY_SMOOTH), !!r->cull),
        GF3D_PACKET(0x0a60, !!(f & GFX2_RS_OFFSET_POINT),
                    !!(f & GFX2_RS_OFFSET_LINE), !!(f & GFX2_RS_OFFSET_FILL)));
    if (f & (GFX2_RS_OFFSET_POINT | GFX2_RS_OFFSET_LINE | GFX2_RS_OFFSET_FILL))
        GF3D_EMIT(g->ch, dl, 0x0a78, r->offset_factor, r->offset_units);
    GF3D_BATCH(g->ch, dl,
        GF3D_PACKET(0x03b8, r->line_width ? r->line_width & 0xff : 8,
                    !!(f & GFX2_RS_LINE_SMOOTH)),
        GF3D_PACKET(0x142c, !!(f & GFX2_RS_TWO_SIDE)),
        GF3D_PACKET(0x1ee0, r->point_size ? r->point_size : 0x3f800000),
        GF3D_PACKET(0x1454, 0),
        GF3D_PACKET(0x1d78, f & GFX2_RS_DEPTH_CLAMP ? 0x10 : 1));
    return 0;
}

int gf3d_raster_ext_check(struct gf_v2 *g, const struct gfx2_ext *x,
                          const struct gfx2_3d_state *st, struct gf3d_need *need)
{
    need->words += st->raster && (st->raster->flags & GFX2_RS_STIPPLE) ? 41 : 8;
    return 0;
}

int gf3d_raster_ext(struct gf_v2 *g, const struct gfx2_ext *x,
                    const struct gfx2_3d_state *st, u32 dl)
{
    static const GFX2_3dRaster default_raster;
    const GFX2_3dRaster *r = st->raster ? st->raster : &default_raster;
    u32 f = r->flags, samples = (~r->sample_off & 0xffff) << 16, planes = 0;
    if (f & GFX2_RS_ALPHA_ONE) samples |= 0x100;
    if (f & GFX2_RS_ALPHA_COVERAGE) samples |= 0x10;
    if (f & GFX2_RS_MULTISAMPLE) samples |= 1;
    GF3D_EMIT(g->ch, dl, 0x1d7c, samples);
    GF3D_EMIT(g->ch, dl, 0x1ee8, r->sprite ? 1 | r->sprite << 8 : 0);
    GF3D_EMIT(g->ch, dl, 0x147c, !!(f & GFX2_RS_STIPPLE));
    if (f & GFX2_RS_STIPPLE) {
        int rc = gf2_emit(g->ch, GF3D_SUBC, 0x1480, false, r->stipple, 32, dl);
        if (rc) return rc;
    }
    for (u32 i = 0; i < 6; ++i)
        if (r->clip_planes & (1u << i)) planes |= 2u << (4*i);
    GF3D_EMIT(g->ch, dl, 0x1478, planes);
    return 0;
}
