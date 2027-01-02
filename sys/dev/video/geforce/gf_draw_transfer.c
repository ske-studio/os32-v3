/* D2 sections 2.2-2.3. The confirmed display state owns each head's front. */
#include "gf_draw_transfer.h"
#include "kstring.h"
#include "kdebug_measure.h"
#include "geforce_module.h"
#include "display/api.h"
#include "kmalloc.h"

int gf_draw_plan(struct gf_v2 *g, const struct gfx2_exec *ex,
                 const struct gf3_surface *src, const struct gf3_surface *dst,
                 struct gf_draw_copy *copy)
{
    const GFX2_Op *op = ex->op;
    struct gf3_rect r = {ex->clip.x, ex->clip.y, ex->clip.w, ex->clip.h};
    struct gf3_rect sr = {op->sx + r.x - op->dx, op->sy + r.y - op->dy, r.w, r.h};
    struct gf3_format fmt;
    int rc;
    if (op->op == GFX2_OP_STRETCH) {
        rc = gf3_scale_check(g->g3, src, dst,
            (struct gf3_rect){op->sx, op->sy, op->sw, op->sh},
            (struct gf3_rect){op->dx, op->dy, op->dw, op->dh}, r,
            !!(op->flags & GFX2_F_FILTER));
    } else if (!src->dma && !dst->dma) {
        rc = gf3_copy_check(g->g3, ex->src == ex->dst ? dst : src, dst, sr, r.x, r.y);
    } else {
        rc = gf3_surface_check(g->g3, src, sr, GF3_USE_BYTES, &fmt, &copy->src);
        if (!rc) rc = gf3_surface_check(g->g3, dst, r, GF3_USE_BYTES, &fmt, &copy->dst);
        copy->in_dma = src->dma ? src->dma : GF3_HANDLE_VRAM_DMA;
        copy->out_dma = dst->dma ? dst->dma : GF3_HANDLE_VRAM_DMA;
    }
    /* A real surface the engine cannot address is a misfit, not a bad argument. */
    return rc == GF3_ERANGE || rc == GF3_EFORMAT ? OS32_ERR_NOSYS : gf_v2_rc(rc);
}

/* DRAW is private S or reserved V. Both entries take the same rectangle. */
static __attribute__((noinline)) int draw_view(const struct gfx2_surf *draw, struct gf3_rect r, struct gf3_surface *v)
{
    if (draw->fmt < GFX2_FMT_INDEX8 || draw->fmt > GFX2_FMT_XRGB8888 ||
        r.x > draw->w || r.w > draw->w-r.x || r.y > draw->h || r.h > draw->h-r.y)
        return OS32_ERR_INVAL;
    *v = (struct gf3_surface){draw->gpu_off, draw->bytes, draw->pitch, draw->w, draw->h,
                              draw->fmt - GFX2_FMT_INDEX8, draw->priv[0], draw->priv[1]};
    return 0;
}

/* The band starts at the requested pixel. */
int gf_draw_rows(const struct gfx2_surf *draw, bool write, struct gf3_rect r,
                 struct gf3_ram *band)
{
    struct gf3_surface v;
    int rc = draw_view(draw, r, &v);
    if (rc) return rc;
    if (draw->pool == GFX2_POOL_VRAM) {
        struct gf_v2 *g = &gf_v2_inst;
        u32 dl;
        rc = gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl);
        if (!rc) rc = write ? gf3_upload(g->g3, &v, r, band, false, dl)
                            : gf3_download(g->g3, &v, r, band, dl);
        return gf_v2_rc(rc);
    }
    if (draw->pool != GFX2_POOL_SYSMEM || !draw->kva) return OS32_ERR_NOSYS;
    struct gf3_format f;
    struct gf3_span span;
    rc = gf3_format_get(v.fmt, &f);
    if (!rc) rc = gf3_span_check(0, draw->bytes, draw->pitch, draw->w*f.cpp, draw->h, &span);
    if (!rc) rc = gf3_ram_check(band, r.w*f.cpp, r.h, &span);
    if (rc) return gf_v2_rc(rc);
    for (u32 i = 0; i < r.h; ++i) {
        u8 *row = draw->kva + (r.y+i)*draw->pitch + r.x*f.cpp;
        u8 *p = (u8 *)band->ptr + i*band->pitch;
        u8 *dst = write ? row : p;
        const u8 *src = write ? p : row;
        kmemcpy(dst, src, span.rowbytes);
    }
    return 0;
}

/* A byte-addressable front can still be unsuitable for both BLIT and IFC. */
static int present_bands(struct gf4_ctx *c, const struct gf3_surface *v,
                         const struct gf3_surface *front, struct gf3_rect r, u32 dy)
{
    struct gf3_format fmt;
    struct gf3_span span;
    struct gf3_rect dst = r;
    dst.y += dy;
    if (v->fmt != front->fmt) return OS32_ERR_NOSYS;
    int rc = gf3_surface_check(c->accel, front, dst, GF3_USE_BYTES, &fmt, &span);
    if (rc == GF3_ERANGE || rc == GF3_EFORMAT) return OS32_ERR_NOSYS;
    if (rc) return gf_v2_rc(rc);
    if (!c->ch->staging_live) return OS32_ERR_NOSPC;
    u32 rows = GFX2_SW_ROW_BYTES / span.rowbytes;
    if (!rows) return OS32_ERR_NOSYS;
    if (rows > r.h) rows = r.h;
    u32 bytes = rows * span.rowbytes;
    struct gf3_ram band = {kmalloc(bytes), bytes, span.rowbytes};
    if (!band.ptr) return OS32_ERR_NOSPC;
    for (u32 left = r.h; left && !rc; left -= r.h) {
        u32 dl;
        r.h = left < rows ? left : rows;
        rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
        if (!rc) rc = gf3_download(c->accel, v, r, &band, dl);
        if (!rc) rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
        dst.y = r.y + dy;
        dst.h = r.h;
        if (!rc && front->off) rc = gf3_upload(c->accel, front, dst, &band, true, dl);
        if (rc) rc = gf_v2_rc(rc);
        else if (!front->off) {
            span.rows = r.h;
            rc = gf_draw_home(front->bytes, &span, &band, dl);
            span.off += r.h * span.pitch;
        }
        KDEBUG_ACCOUNT(if (!rc) geforce_context->counters->present_bytes += r.w * r.h * fmt.cpp);
        r.y += r.h;
    }
    kfree(band.ptr);
    return rc;
}

struct gf_mirror gf_mirror[GF4_HEADS];

static int front_rows(struct gf4_ctx *c, const struct gfx2_surf *draw, struct gf3_rect r,
                      const void *in, const struct gf3_surface *front, u32 dy)
{
    if (front->fmt != GF3_INDEX8 && front->fmt != GF3_RGB565 &&
        front->fmt != GF3_XRGB8888) return OS32_ERR_NOSYS;
    struct gf3_surface v;
    int rc = draw ? draw_view(draw, r, &v) : 0;
    if (rc || !r.w || !r.h) return rc;
    if (draw && draw->pool == GFX2_POOL_VRAM) {
        rc = gf3_copy_check(c->accel, &v, front, r, r.x, r.y + dy);
        if (rc == GF3_ERANGE || rc == GF3_EFORMAT || rc == GF3_EUNSUPPORTED)
            return present_bands(c, &v, front, r, dy);
        if (rc) return gf_v2_rc(rc);
    }
    u32 dl;
    rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
    if (rc) return gf_v2_rc(rc);
    if (draw && draw->pool == GFX2_POOL_VRAM)
        return gf_v2_rc(gf3_copy(c->accel, &v, front, r, r.x, r.y + dy, 3, U32_MAX, dl));
    if (draw && (draw->pool != GFX2_POOL_SYSMEM || !draw->kva)) return OS32_ERR_NOSYS;

    struct gf3_format fmt;
    struct gf3_span span, band;
    rc = gf3_format_get(draw ? v.fmt : front->fmt, &fmt);
    if (rc) return gf_v2_rc(rc);
    struct gf3_ram ram = {(u8 *)in, r.w * fmt.cpp, r.w * fmt.cpp};
    if (draw) {
        u32 first = r.y*draw->pitch + r.x*fmt.cpp;
        ram = (struct gf3_ram){draw->kva + first, draw->bytes - first, draw->pitch};
    }
    r.y += dy;
    if (front->off) {
        rc = gf_v2_rc(gf3_upload(c->accel, front, r, &ram, false, dl));
        KDEBUG_ACCOUNT(if (!rc) geforce_context->counters->present_bytes += r.w * r.h * fmt.cpp);
        return rc;
    }
    rc = gf3_surface_check(c->accel, front, r, GF3_USE_BYTES, &fmt, &span);
    if (!rc) rc = gf3_ram_check(&ram, span.rowbytes, span.rows, &band);
    if (rc) return gf_v2_rc(rc);
    rc = gf_draw_home(front->bytes, &span, &ram, dl);
    KDEBUG_ACCOUNT(if (!rc) geforce_context->counters->present_bytes += span.rowbytes * span.rows);
    return rc;
}

int gf_draw_restore(struct gf4_ctx *c, u32 head, const struct gfx2_surf *draw)
{
    struct gf3_rect full = {0, 0, draw->w, draw->h};
    return front_rows(c, draw, full, NULL, &gf_mirror[head].home, 0);
}

static int write_front(u32 head, const struct gfx2_surf *draw, struct gf3_rect r,
                      const void *in)
{
    const struct gf4_test_ops *ops = gf_v2_disp();
    if (!ops || !ops->ctx || !ops->ctx->state || head >= GF4_HEADS ||
        !ops->ctx->state->head[head].enabled) return OS32_ERR_NOSYS;
    struct gf4_ctx *c = ops->ctx;
    const struct gf3_surface *front = &c->state->head[head].front;
    const struct gfx2_surf *s = gf_mirror[head].surf;
    if (!s) return front_rows(c, draw, r, in, front, 0);
    struct gf3_surface both;
    int rc = draw_view(s, r, &both);
    if (!rc) rc = front_rows(c, draw, r, in, &both, 0);
    if (!rc) rc = front_rows(c, draw, r, in, &both, s->h / 2);
    return rc;
}

int gf_draw_present(u32 head, const struct gfx2_surf *draw, struct gf3_rect r)
{
    return write_front(head, draw, r, NULL);
}

/* Same copy as front_rows, left in the channel. The HAL records its fence. */
int gf_draw_present_emit(u32 head, const struct gfx2_surf *draw, struct gf3_rect r)
{
    const struct gf4_test_ops *ops = gf_v2_disp();
    if (!ops || !ops->ctx || !ops->ctx->state || head >= GF4_HEADS ||
        !ops->ctx->state->head[head].enabled || gf_mirror[head].surf) return OS32_ERR_NOSYS;
    struct gf4_ctx *c = ops->ctx;
    const struct gf3_surface *front = &ops->ctx->state->head[head].front;
    struct gf3_surface v;
    u32 dl;
    int rc = draw_view(draw, r, &v);
    if (rc) return rc;
    if (gf3_copy_check(c->accel, &v, front, r, r.x, r.y)) return OS32_ERR_NOSYS;
    rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
    if (!rc) rc = gf3_copy_emit(c->accel, &v, front, r, r.x, r.y, 3, U32_MAX, dl);
    return gf_v2_rc(rc);
}

int gf_draw_front(u32 head, struct gf3_rect r, const void *in)
{
    return write_front(head, NULL, r, in);
}
