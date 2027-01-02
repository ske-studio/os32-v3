/* GFX3D_RECORDS §5.1, RAGE128_HW2 §7. */
#include "r128_send.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

int r128_3d_layout(void *ctx, const struct gfx2_surf *s, struct gfx2_surf_layout *out)
{
    (void)ctx;
    if (s->tiling) return OS32_ERR_NOSYS;
    if (s->pool == GFX2_POOL_GART && s->shape == GFX2_SHAPE_2D &&
        s->levels == 1 && s->samples == 1 && s->fmt == GFX2_FMT_INDEX8 &&
        !(s->w & 3) && s->w <= 16384 - 32) {
        u32 pitch = (s->w + 32 + 15) & ~15u;
        out->align = 32;
        out->bytes = pitch * s->h;
        out->level[0] = (GFX2_SurfaceLevel){32, pitch, out->bytes - 32};
        return 0;
    }
    if (s->usage & GFX2_USE_TEXTURE) return r128_3d_tex_layout(s, out);
    out->align = 32;
    out->flags = 0;
    if (s->shape == GFX2_SHAPE_BUFFER) {
        out->bytes = s->bytes;
        return 0;
    }
    if (!(s->usage & GFX2_USE_TARGET) || s->shape != GFX2_SHAPE_2D ||
        s->levels != 1 || s->samples != 1) return OS32_ERR_NOSYS;
    if (s->w > 2048 || s->h > 2048) return OS32_ERR_NOSYS;
    bool z = s->fmt == GFX2_FMT_Z16 || s->fmt == GFX2_FMT_Z24S8;
    if (!z && r128_datatype(s->fmt) < 3) return OS32_ERR_NOSYS;
    u32 cpp = z ? (s->fmt == GFX2_FMT_Z16 ? 2 : 4) : r128_cpp(s->fmt);
    u32 pitch = z ? ((s->w + 63) & ~63u) * cpp : ((s->w + 7) & ~7u) * cpp;
    out->flags = z ? GFX2_LAYOUT_RAW : 0;
    out->bytes = pitch * (z ? (s->h + 15) & ~15u : s->h);
    out->level[0] = (GFX2_SurfaceLevel){0, pitch, out->bytes};
    return 0;
}

/* 面は段の表を持たない。texture の段は作成時と同じ計算で引く。 */
static int level(const struct gfx2_ext *x, const GFX2_3dRef *ref, struct gfx2_surf *v)
{
    const struct gfx2_surf *s = gfx2_ext_surf(x, ref->sid);
    if (s->pool != GFX2_POOL_VRAM || s->tiling) return OS32_ERR_NOSYS;
    u32 w, h;
    gfx2_3d_ref_size(x, ref, &w, &h);
    v->w = w;
    v->h = h;
    v->pool = s->pool;
    v->fmt = s->fmt;
    v->raw = s->raw;
    v->pitch = s->pitch;
    v->gpu_off = s->gpu_off;
    if (ref->level) {
        struct gfx2_surf_layout l;
        kmemset(&l, 0, sizeof(l));
        l.levels = s->levels;
        int rc = r128_3d_tex_layout(s, &l);
        if (rc) return rc;
        v->gpu_off += l.level[ref->level].off;
        v->pitch = l.level[ref->level].pitch;
    }
    if ((v->gpu_off & 31) || v->pitch % (8 * r128_cpp(v->fmt))) return OS32_ERR_NOSYS;
    return 0;
}

static int copy(const struct gfx2_ext *x, const GFX2_3dCopy *c, bool emit)
{
    struct gfx2_surf src, dst;
    int rc = level(x, &c->src, &src);
    if (!rc) rc = level(x, &c->dst, &dst);
    if (rc) return rc;
    if (src.raw || dst.raw || src.w < 8 || dst.w < 8 ||
        src.fmt == GFX2_FMT_L8 || dst.fmt == GFX2_FMT_L8) return OS32_ERR_NOSYS;
    /* 同じ段で交わる矩形は中核の copy_record が断る。 */
    bool scale = c->sw != c->dw || c->sh != c->dh;
    GFX2_Op op;
    struct gfx2_exec ex;
    kmemset(&op, 0, sizeof(op));
    kmemset(&ex, 0, sizeof(ex));
    op.op = scale ? GFX2_OP_STRETCH : GFX2_OP_COPY;
    op.rop = 0xcc;
    op.sx = c->sx;
    op.sy = c->sy;
    op.sw = c->sw;
    op.sh = c->sh;
    op.dx = c->dx;
    op.dy = c->dy;
    op.dw = c->dw;
    op.dh = c->dh;
    if (scale && c->filter) op.flags = GFX2_F_FILTER;
    ex.op = &op;
    ex.src = &src;
    ex.dst = &dst;
    ex.planemask = ~0u;
    ex.clip = (struct gfx2_rect){c->dx, c->dy, c->dw, c->dh};
    if (scale) return emit ? r128_scale_emit(&ex) : r128_scale_check(&ex);
    return emit ? r128_2d_emit(&ex) : r128_2d_check(&ex);
}

static u32 pack(u32 type, u32 color)
{
    u32 r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
    if (type == 4) return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3);
    if (type == 3) return (color >> 31) << 15 | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
    return color;
}

static int paint(u32 type, u32 po, u32 value, u32 mask, struct gfx2_rect r)
{
    bool masked = !(po & 0x80000000) || mask != ~0u;
    u32 *p = r128_words;
    if (masked) r128_put(&p, 0x16cc, mask);
    r128_pkt3(p++, 0x9a00, 5);
    *p++ = (masked ? 0x30f030d2 : 0x70f030d2) | type << 8;
    *p++ = po;
    *p++ = value;
    *p++ = r128_xy(r.x, r.y);
    *p++ = r128_xy(r.w, r.h);
    if (masked) r128_put(&p, 0x16cc, ~0u);
    return r128_send(r128_words, p - r128_words);
}

static int clear(const struct gfx2_ext *x, const GFX2_3dTarget *t, const struct gfx2_surf *color,
                 const GFX2_3dClear *c, struct gfx2_rect r)
{
    r128_engine_use(0);
    if (r128_role) return OS32_ERR_IO;
    if (c->mask & 0xf0) {
        u32 type = r128_datatype(color->fmt);
        bool alpha = color->fmt == GFX2_FMT_ARGB1555 || color->fmt == GFX2_FMT_ARGB8888;
        u32 mask = ((c->mask & 16) ? 0xff0000 : 0) | ((c->mask & 32) ? 0xff00 : 0) |
                   ((c->mask & 64) ? 255 : 0) | (alpha && (c->mask & 128) ? 0xff000000 : 0);
        int rc = paint(type, r128_pitch_offset(color), pack(type, c->color), pack(type, mask), r);
        if (rc) return rc;
    }
    if (!(c->mask & 3)) return 0;
    const struct gfx2_surf *z = gfx2_ext_surf(x, t->depth.sid);
    bool z16 = z->fmt == GFX2_FMT_Z16;
    u32 po = 0x80000000 | (z->pitch / (z16 ? 16 : 32)) << 21 | (z->gpu_off >> 5);
    u32 value = z16 ? c->depth & 0xffff : (c->depth & 0xffffff) | c->stencil << 24;
    u32 mask = z16 || (c->mask & 3) == 3 ? ~0u : (c->mask & 1) ? 0xffffff : 0xff000000;
    return paint(z16 ? 4 : 6, po, value, mask, r);
}

static int state(const struct gfx2_ext *x, const struct gfx2_3d_state *st,
                 const struct gfx2_surf *color, struct gfx2_rect r, bool stipple)
{
    u32 *p = r128_words;
    r128_put(&p, 0x1a00, 0xc701018a | (st->tex[1] ? 0x200 : 0));
    r128_pkt0(p++, 0x1c80, 4);
    *p++ = r128_pitch_offset(color);
    *p++ = (stipple ? 0x7acc309a : 0x7acc30da) | r128_datatype(color->fmt) << 8;
    *p++ = r128_xy(r.y, r.x);
    *p++ = r128_xy(r.y + r.h - 1, r.x + r.w - 1);
    int rc = r128_send(r128_words, p - r128_words);
    if (!rc) rc = r128_3d_state(x, st);
    for (u32 i = 0; !rc && i < 2; i++)
        if (st->tex[i]) rc = r128_3d_tex(x, st, i);
    return rc;
}

static int walk(const struct gfx2_ext *x, bool emit)
{
    struct gfx2_3d_state st;
    kmemset(&st, 0, sizeof(st));
    struct gfx2_surf color;
    bool dirty = true, previous = false;
    const GFX2_ExtHeader *p = NULL;
    while ((p = gfx2_ext_next(x, p))) {
        const void *rec = p;
        int rc = 0;
        if (p->code == GFX2_EXT_3D_TARGET) {
            const GFX2_3dTarget *t = rec;
            if (t->op) {
                rc = copy(x, rec, emit);
                if (rc) return rc;
                continue;
            }
            if (t->ncolor != 1 || (t->depth.sid &&
                gfx2_ext_surf(x, t->depth.sid)->pool != GFX2_POOL_VRAM)) return OS32_ERR_NOSYS;
            if (emit) r128_engine_use(0);   /* 前の描き先を掃く。次に texture で読める */
            if (r128_datatype(gfx2_ext_surf(x, t->color[0].sid)->fmt) < 3)
                return OS32_ERR_NOSYS;
            rc = level(x, t->color, &color);
            if (rc) return rc;
        }
        bool draw = p->code == GFX2_EXT_3D_DRAW;
        if (!draw && p->code != GFX2_EXT_3D_CLEAR) {
            if (p->code == GFX2_EXT_MPEG_BLOCK || p->code == GFX2_EXT_MPEG_PICTURE ||
                p->code == GFX2_EXT_3D_QUERY ||
                p->code == GFX2_EXT_3D_CONSTANT ||
                (p->code == GFX2_EXT_3D_PROGRAM && ((const GFX2_3dProgram *)rec)->lang) ||
                (p->code == GFX2_EXT_3D_TEXTURE && ((const GFX2_3dTexture *)rec)->unit >= 2))
                return OS32_ERR_NOSYS;
            gfx2_3d_apply(&st, p);
            dirty = true;
            continue;
        }
        if (!emit) {
            rc = r128_3d_state_check(x, &st);
            for (u32 i = 0; draw && !rc && i < 2; i++)
                if (st.tex[i]) rc = r128_3d_tex_check(x, &st, i);
            if (draw && !rc) rc = r128_3d_draw_check(x, &st, rec);
        } else {
            struct gfx2_rect r;
            if (!gfx2_3d_rect(x, &st, !draw, &r)) continue;
            if (!draw) rc = clear(x, st.target, &color, rec, r);
            else {
                const GFX2_3dDraw *d = rec;
                bool stipple = st.raster && (st.raster->flags & GFX2_RS_STIPPLE) && d->prim >= 5;
                if (r128_role != 2 || previous != stipple) dirty = true;
                r128_engine_use(2);
                if (r128_role != 2) return OS32_ERR_IO;
                if (dirty) rc = state(x, &st, &color, r, stipple);
                previous = stipple;
                dirty = false;
                if (!rc) rc = r128_3d_draw(x, &st, d);
            }
        }
        if (rc) return rc;
    }
    return 0;
}

int r128_3d_check(void *ctx, const struct gfx2_ext *x)
{
    (void)ctx;
    return r128_send_kind() < 2 ? OS32_ERR_NOSYS : walk(x, false);
}

int r128_3d_emit(void *ctx, const struct gfx2_ext *x)
{
    (void)ctx;
    int rc = walk(x, true);
    r128_engine_use(0);
    return rc ? rc : r128_role ? OS32_ERR_IO : 0;
}
