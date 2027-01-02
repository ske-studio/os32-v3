/* Pure provider admission shared by check and issue. */
#include "gf_draw_transfer.h"
#include "gf3d.h"

static int supported_surface(const struct gfx2_surf *s)
{
    return s && (s->pool == GFX2_POOL_VRAM || s->pool == GFX2_POOL_GART) &&
        s->fmt >= GFX2_FMT_INDEX8 && s->fmt <= GFX2_FMT_ARGB8888;
}

static int check_shape(const struct gf_v2 *g, const struct gfx2_exec *ex)
{
    if (g->lost || !g->g3) return OS32_ERR_NOSYS;
    const GFX2_Op *op = ex->op;
    const struct gfx2_surf *d = ex->dst, *s = ex->src;
    if (op->flags & (GFX2_F_SRCKEY | GFX2_F_DSTKEY | GFX2_F_ALPHA_PIXEL)) return OS32_ERR_NOSYS;
    if (op->op == GFX2_OP_READBACK || op->op == GFX2_OP_HOSTDATA) {
        const struct gfx2_surf *v = op->op == GFX2_OP_READBACK ? s : d;
        return v && v->pool == GFX2_POOL_VRAM &&
            (supported_surface(v) || v->fmt == GFX2_FMT_A8 || v->fmt == GFX2_FMT_L8 ||
             v->fmt == GFX2_FMT_ARGB1555) ? 0 : OS32_ERR_NOSYS;
    }
    if (!supported_surface(d)) return OS32_ERR_NOSYS;
    if (d->pool == GFX2_POOL_GART)
        return op->op == GFX2_OP_COPY && op->rop == 0xcc &&
            !(op->flags & (GFX2_F_PAT | GFX2_F_FILTER)) &&
            supported_surface(s) && s->fmt == d->fmt
            ? 0 : OS32_ERR_NOSYS;
    if (s && s->pool == GFX2_POOL_GART && op->op != GFX2_OP_STRETCH)
        return op->op == GFX2_OP_COPY && op->rop == 0xcc &&
            !(op->flags & (GFX2_F_PAT | GFX2_F_FILTER)) &&
            d->pool == GFX2_POOL_VRAM && s->fmt == d->fmt ? 0 : OS32_ERR_NOSYS;
    switch (op->op) {
    case GFX2_OP_STRETCH: {
        /* fmt_src_stretch has one shared ratio range. Only advertise
         * this restricted pair through the concrete operation check. */
        if (d->fmt == GFX2_FMT_INDEX8)
            return s && s != d && s->fmt == d->fmt && s->pool == GFX2_POOL_VRAM &&
                !s->tiling && !d->tiling && op->rop == GFX2_ROP_SRCCOPY &&
                !(op->flags & ~GFX2_F_CLIP) ? 0 : OS32_ERR_NOSYS;
        static const u32 targets = (1u << GFX2_FMT_RGB565) | (1u << GFX2_FMT_XRGB8888);
        return s && (s->pool == GFX2_POOL_VRAM || s->pool == GFX2_POOL_GART) &&
            gf_v2_scale_registered(s->fmt) && (targets & (1u << d->fmt)) &&
            op->rop == GFX2_ROP_SRCCOPY && !(op->flags & GFX2_F_PAT)
            ? 0 : OS32_ERR_NOSYS;
    }
    case GFX2_OP_COPY:
        if (!supported_surface(s) || s->fmt != d->fmt) return OS32_ERR_NOSYS;
        /* fall through */
    case GFX2_OP_FILL:
        if (op->flags & GFX2_F_FILTER) return OS32_ERR_NOSYS;
        /* The pattern object cannot preserve destination alpha. */
        if (d->fmt == GFX2_FMT_ARGB8888 && ((op->flags & GFX2_F_PAT) ||
            op->rop != (op->op == GFX2_OP_FILL ? GFX2_ROP_PATCOPY : GFX2_ROP_SRCCOPY)))
            return OS32_ERR_NOSYS;
        if (ex->pat && (op->flags & GFX2_F_PAT) &&
            (ex->pat->kind > GF3_PAT_COLOR || (ex->pat->bg.x & GFX2_CX_TRANSPARENT)))
            return OS32_ERR_NOSYS;
        return 0;
    case GFX2_OP_MONO:
        return 0;
    default: return OS32_ERR_NOSYS;
    }
}

u32 gf_v2_fullmask(u32 fmt)
{
    switch (fmt) {
    case GFX2_FMT_INDEX8: case GFX2_FMT_A8: case GFX2_FMT_L8: return 0xffu;
    case GFX2_FMT_RGB565: case GFX2_FMT_ARGB1555: return 0xffffu;
    }
    return ~0u;
}

static const u8 fill[] = {0x00,0xa0,0x50,0xf0,0x0a,0xaa,0x5a,0xfa,
                              0x05,0xa5,0x55,0xf5,0x0f,0xaf,0x5f,0xff};

static int rop_alu(const u8 *rops, u32 rop)
{
    for (int i = 0; i < 16; ++i)
        if (rops[i] == rop) return i;
    return -1;
}

int gf_v2_fill_alu(u32 rop)
{
    return rop_alu(fill, rop);
}

static int masked(const struct gfx2_exec *ex, struct gf_draw_copy *copy)
{
    static const u8 blit[] = {0x00,0x88,0x44,0xcc,0x22,0xaa,0x66,0xee,
                              0x11,0x99,0x55,0xdd,0x33,0xbb,0x77,0xff};
    const GFX2_Op *op = ex->op;
    if (ex->dst->fmt > GFX2_FMT_XRGB8888 || ex->dst->pool != GFX2_POOL_VRAM ||
        (op->flags & GFX2_F_PAT) || (op->op != GFX2_OP_FILL &&
        (op->op != GFX2_OP_COPY || ex->src->pool != GFX2_POOL_VRAM)))
        return OS32_ERR_NOSYS;
    int alu = op->op == GFX2_OP_FILL ? gf_v2_fill_alu(op->rop) : rop_alu(blit, op->rop);
    if (alu < 0 || !gf_v2_mask_registered(ex->dst->fmt, op->op, alu)) return OS32_ERR_NOSYS;
    copy->alu = alu;
    return 0;
}

static int fit(int rc)
{
    return rc == GF3_ERANGE || rc == GF3_EFORMAT ? OS32_ERR_NOSYS : gf_v2_rc(rc);
}

int gf_v2_scale_geom(struct gf_v2 *g, const struct gfx2_exec *ex,
                     const struct gf3_surface *src, const struct gf3_surface *dst)
{
    const GFX2_Op *op = ex->op;
    if (op->op != GFX2_OP_STRETCH || op->dx < 0 || op->dy < 0 ||
        ex->clip.w <= 0 || ex->clip.h <= 0)
        return OS32_ERR_NOSYS;
    return gf_draw_plan(g, ex, src, dst, NULL);
}

int gf_v2_plan(struct gf_v2 *g, const struct gfx2_exec *ex, struct gf_draw_copy *copy)
{
    if (gf3d_quad_op(ex->op)) return gf3d_quad_check(g, ex);
    int rc = check_shape(g, ex);
    if (rc || ex->clip.w <= 0 || ex->clip.h <= 0) return rc;
    const GFX2_Op *op = ex->op;
    struct gf3_surface *src = &copy->source, *dst = &copy->target;
    struct gf3_rect r = {ex->clip.x, ex->clip.y, ex->clip.w, ex->clip.h};
    if (ex->dst && (ex->planemask & gf_v2_fullmask(ex->dst->fmt)) != gf_v2_fullmask(ex->dst->fmt)) {
        rc = masked(ex, copy);
        if (rc) return rc;
    }
    if (op->op == GFX2_OP_MONO &&
        (ex->clip.x != op->dx || ex->clip.y != op->dy ||
         r.w != op->dw || r.h != op->dh)) return OS32_ERR_NOSYS;
    /* The engine would drop every pixel of a zero-alpha one-color expand. */
    if ((op->bg.x & GFX2_CX_TRANSPARENT) && op->op == GFX2_OP_MONO &&
        ex->dst->fmt == GFX2_FMT_ARGB8888 && !(op->fg.v >> 24)) return OS32_ERR_NOSYS;
    if (op->op != GFX2_OP_READBACK) {
        rc = surface_for_gf3(g, ex->dst, dst);
        if (rc) return fit(rc);
    }
    if (op->op == GFX2_OP_COPY || op->op == GFX2_OP_STRETCH || op->op == GFX2_OP_READBACK) {
        if (op->op == GFX2_OP_COPY && ex->src == ex->dst) *src = *dst;
        else rc = surface_for_gf3(g, ex->src, src);
        if (rc) return fit(rc);
    }
    if (op->op == GFX2_OP_STRETCH) return gf_v2_scale_geom(g, ex, src, dst);
    if (op->op == GFX2_OP_COPY) {
        rc = gf_draw_plan(g, ex, src, dst, copy);
        if (!rc && src->dma && dst->dma &&
            copy->src.off < copy->dst.off + copy->dst.bytes &&
            copy->dst.off < copy->src.off + copy->src.bytes)
            return OS32_ERR_NOSYS;
        return rc;
    }
    if (op->op == GFX2_OP_READBACK || op->op == GFX2_OP_HOSTDATA) {
        bool upload = op->op == GFX2_OP_HOSTDATA;
        rc = gf3_transfer_check(g->g3, upload ? dst : src, r, upload, &copy->staging);
        if (!rc && copy->staging && !g->ch->staging_live) return OS32_ERR_NOSPC;
        return fit(rc);
    }
    struct gf3_format fmt;
    struct gf3_span span;
    return fit(gf3_surface_check(g->g3, dst, r, GF3_USE_GDI, &fmt, &span));
}
