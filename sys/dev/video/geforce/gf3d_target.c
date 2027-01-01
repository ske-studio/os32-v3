/* GFX3D_GEFORCE §4.4 */
#include "gf_v2.h"
#include "gf3d.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

struct attachment {
    u32 pos, pitch, linear, fmt, samples;
};

static int attachment(struct gf_v2 *g, const struct gfx2_ext *x,
                      const GFX2_3dRef *ref, struct attachment *a)
{
    const struct gfx2_surf *s = gfx2_ext_surf(x, ref->sid);
    u32 off;
    if (!gf3d_target_format(s->fmt)) return OS32_ERR_NOSYS;
    int rc = gf3d_level(g, s, ref, &off, &a->pitch, &a->linear);
    if (rc) return rc;
    a->pos = s->gpu_off + off;
    a->fmt = s->fmt;
    a->samples = s->samples;
    if (!a->linear) a->pitch = 4096;
    if ((a->pos & 63) || (a->pitch & 63) || a->pitch > 0xffff) return OS32_ERR_NOSYS;
    return 0;
}

static int attachments(struct gf_v2 *g, const struct gfx2_ext *x,
                       const GFX2_3dTarget *t, struct attachment *color, struct attachment *z)
{
    for (u32 i = 0; i < t->ncolor; ++i) {
        int rc = attachment(g, x, &t->color[i], &color[i]);
        if (rc) return rc;
    }
    if (t->depth.sid) return attachment(g, x, &t->depth, z);
    return 0;
}

int gf3d_target_check(struct gf_v2 *g, const struct gfx2_ext *x,
                      const struct gfx2_3d_state *st, struct gf3d_need *need)
{
    struct attachment color[4], z;
    int rc = attachments(g, x, st->target, color, &z);
    /* One format word selects linear or swizzled for colour and depth together. */
    if (!rc && st->target->ncolor && st->target->depth.sid && color[0].linear != z.linear)
        rc = OS32_ERR_NOSYS;
    if (!rc) need->words += 50;
    return rc;
}

static int scissor(struct gf_v2 *g, const struct gfx2_rect *r, u32 dl)
{
    GF3D_EMIT(g->ch, dl, 0x08c0, (u32)r->w << 16 | r->x, (u32)r->h << 16 | r->y);
    return 0;
}

static int target_setup(struct gf_v2 *g, const struct attachment *c, struct attachment z,
                        u32 n, u32 w, u32 h, u32 fmt, const GFX2_3dRaster *r, u32 dl)
{
    GF3D_EMIT(g->ch, dl, 0x1da4, 0);
    GF3D_EMIT(g->ch, dl, 0x0200, w << 16, h << 16, fmt);
    GF3D_EMIT(g->ch, dl, 0x02b8, 0, 0, (w - 1) << 16, (h - 1) << 16);
    GF3D_EMIT(g->ch, dl, 0x022c, z.pitch);
    GF3D_EMIT(g->ch, dl, 0x020c, c[0].pitch, c[0].pos, z.pos);
    if (n >= 2) GF3D_EMIT(g->ch, dl, 0x0218, c[1].pos, c[1].pitch);
    for (u32 i = 2; i < n; ++i) {
        GF3D_EMIT(g->ch, dl, 0x0288 + 4 * (i - 2), c[i].pos);
        GF3D_EMIT(g->ch, dl, 0x0280 + 4 * (i - 2), c[i].pitch);
    }
    GF3D_EMIT(g->ch, dl, 0x0220, ((1u << n) - 1) | (n >= 2 ? 0x10 : 0));
    GF3D_EMIT(g->ch, dl, 0x1d88, h);
    if (r && r->scale[0]) {
        GF3D_EMIT(g->ch, dl, 0x0a20, r->translate[0], r->translate[1], r->translate[2],
                  r->translate[3], r->scale[0], r->scale[1], r->scale[2], r->scale[3]);
        GF3D_EMIT(g->ch, dl, 0x0394, r->znear, r->zfar);
    } else {
        const u32 one = 0x3f800000;
        GF3D_EMIT(g->ch, dl, 0x0a20, 0, 0, 0, 0, one, one, one, one);
        GF3D_EMIT(g->ch, dl, 0x0394, 0, one);
    }
    GF3D_EMIT(g->ch, dl, 0x0a00, w << 16, h << 16);
    return 0;
}

int gf3d_target_view(struct gf_v2 *g, const struct gf3d_view *v, u32 dl)
{
    struct attachment c = {.pitch = v->pitch, .pos = v->pos};
    struct gfx2_rect rect = {.w = v->w, .h = v->h};
    int rc = target_setup(g, &c, c, 1, v->w, v->h, 0x148, NULL, dl);
    return rc ? rc : scissor(g, &rect, dl);
}

int gf3d_target(struct gf_v2 *g, const struct gfx2_ext *x,
                const struct gfx2_3d_state *st, u32 dl)
{
    const GFX2_3dTarget *t = st->target;
    const GFX2_3dRaster *r = st->raster;
    struct attachment c[4], z;
    u32 n = t->ncolor, w, h;
    if (attachments(g, x, t, c, &z)) return OS32_ERR_IO;
    gfx2_3d_ref_size(x, n ? t->color : &t->depth, &w, &h);
    if (!n) {
        c[0] = z;
        c[0].fmt = z.fmt == GFX2_FMT_Z16 ? GFX2_FMT_RGB565 : GFX2_FMT_ARGB8888;
    }
    if (!t->depth.sid) {
        z = c[0];
        z.fmt = c[0].fmt == GFX2_FMT_RGB565 ? GFX2_FMT_Z16 : GFX2_FMT_Z24S8;
    }
    u32 fmt = c[0].fmt == GFX2_FMT_RGB565 ? 3 : c[0].fmt == GFX2_FMT_XRGB8888 ? 5 : 8;
    fmt |= z.fmt == GFX2_FMT_Z16 ? 0x20 : 0x40;
    fmt |= c[0].samples == 4 ? 0x4000 : c[0].samples == 2 ? 0x3000 : 0;
    fmt |= c[0].linear ? 0x100 : 0x200 | (__builtin_ctz(w) << 16) | (__builtin_ctz(h) << 24);

    if (!st->program[1] || !st->program[1]->lang) r = NULL;
    int rc = target_setup(g, c, z, n, w, h, fmt, r, dl);
    if (rc) return rc;
    struct gfx2_rect rect;
    return gfx2_3d_rect(x, st, 0, &rect) ? scissor(g, &rect, dl) : 0;
}

int gf3d_clear_check(struct gf_v2 *g, const struct gfx2_ext *x,
                     const struct gfx2_3d_state *st, const GFX2_3dClear *c,
                     struct gf3d_need *need)
{
    need->words += 10;
    return 0;
}

int gf3d_clear(struct gf_v2 *g, const struct gfx2_ext *x,
               const struct gfx2_3d_state *st, const GFX2_3dClear *c, u32 dl)
{
    const GFX2_3dTarget *t = st->target;
    struct gfx2_rect rect;
    if (!gfx2_3d_rect(x, st, 1, &rect)) return 0;
    int rc = scissor(g, &rect, dl);
    if (rc) return rc;
    if (c->mask & 2) GF3D_EMIT(g->ch, dl, 0x0328, 0, 0xff);
    u32 depth = 0, color = 0;
    if (t->depth.sid)
        depth = gfx2_ext_surf(x, t->depth.sid)->fmt == GFX2_FMT_Z16 ?
                c->depth & 0xffff : (c->depth << 8) | (c->stencil & 0xff);
    if ((c->mask & 0xf0) && t->ncolor) {
        u32 fmt = gfx2_ext_surf(x, t->color[0].sid)->fmt;
        if (fmt == GFX2_FMT_RGB565)
            color = ((c->color >> 8) & 0xf800) | ((c->color >> 5) & 0x7e0) |
                    ((c->color >> 3) & 0x1f);
        else
            color = c->color;
    }
    GF3D_EMIT(g->ch, dl, 0x1d8c, depth, color, c->mask);
    return 0;
}

void gf3d_target_caps(GFX2_Caps *o)
{
    o->max_rt = 4;
}
