/* Common software path for packed INDEX8 DRAW operands (D2 §2.4). */
#include "gfx2_sw.h"
#include "kstring.h"

static int supported_surface(const struct gfx2_adapter *a, const struct gfx2_surf *s)
{
    if (s->role == GFX2_ROLE_DRAW)
        return a->head[s->head].binding.screen.transfer_fmt == GFX2_FMT_INDEX8;
    return s->fmt == GFX2_FMT_INDEX8 && s->pool == GFX2_POOL_SYSMEM &&
           !(s->flags & GFX2_SF_ALIAS) && s->kva;
}

int gfx2_packed_check(const struct gfx2_adapter *a, const struct gfx2_exec *ex, u32 *how)
{
    const GFX2_Op *op = ex->op;
    if (ex->pat || (u32)ex->clip.w > GFX2_SW_ROW_BYTES ||
        !supported_surface(a, ex->dst) || (ex->src && !supported_surface(a, ex->src)))
        return 0;
    switch (op->op) {
    case GFX2_OP_FILL:
        if (op->rop != GFX2_ROP_PATCOPY) return 0;
        if (op->fg.v >= 256) return OS32_ERR_INVAL;
        break;
    case GFX2_OP_MONO:
        if (op->fg.v >= 256 || (!(op->bg.x & GFX2_CX_TRANSPARENT) && op->bg.v >= 256))
            return OS32_ERR_INVAL;
        break;
    case GFX2_OP_COPY:
        if (op->rop != GFX2_ROP_SRCCOPY || op->sw != op->dw || op->sh != op->dh)
            return 0;
        break;
    default:
        return 0;
    }
    *how = GFX2_HOW_SW;
    return 0;
}

static int row(struct gfx2_binding *b, const struct gfx2_view *v, u32 write,
               int x, int y, int w, u8 *p)
{
    struct gfx2_rect r = {x, y, w, 1};
    if (b) {
        int rc = gfx2_draw_wait(b);
        if (rc) return rc;
    }
    if (b) return b->ops->rows(b->screen.ctx, write, &r, p, (u32)w);
    u8 *line = v->base + (u32)y * v->pitch + (u32)x;
    if (write) kmemcpy(line, p, (u32)w);
    else kmemcpy(p, line, (u32)w);
    return 0;
}

int gfx2_packed_sw(struct gfx2_binding *src, struct gfx2_binding *dst,
                   const struct gfx2_exec *ex, const struct native_changes *changed)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_rect clip = ex->clip;
    u8 *band = gfx2_sw_rowbuf[0], *old = gfx2_sw_rowbuf[1];
    int copy = op->op == GFX2_OP_COPY, mono = op->op == GFX2_OP_MONO;
    int srckey = op->flags & GFX2_F_SRCKEY, dstkey = op->flags & GFX2_F_DSTKEY;
    int transparent = mono && (op->bg.x & GFX2_CX_TRANSPARENT);
    int sparse = srckey || dstkey || transparent, rc;
    if (clip.w <= 0 || clip.h <= 0) return 0;
    if (op->op == GFX2_OP_FILL) kmemset(band, (int)op->fg.v, (u32)clip.w);
    for (int j = 0; j < clip.h; j++) {
        int y = clip.y + (copy && ex->src == ex->dst && op->dy > op->sy ? clip.h - 1 - j : j);
        if (copy) {
            rc = row(src, &ex->sv, 0, op->sx + (clip.x - op->dx), op->sy + (y - op->dy), clip.w, band);
            if (!rc && dstkey) rc = row(dst, &ex->dv, 0, clip.x, y, clip.w, old);
            if (rc) return rc;
        }
        const u8 *bits = mono ? ex->cpu + (u32)(y - op->dy) * ex->cpu_pitch : NULL;
        int start = 0;
        for (int i = 0; i <= clip.w; i++) {
            if (i < clip.w) {
                if (mono) {
                    u32 bit = (u32)(clip.x + i - op->dx);
                    int set = bits[bit >> 3] & (0x80u >> (bit & 7));
                    band[i] = (u8)(set ? op->fg.v : op->bg.v);
                    if (set || !transparent) continue;
                } else if ((!srckey || band[i] < op->skey.v || band[i] > op->skey.x) &&
                           (!dstkey || (old[i] >= op->dkey.v && old[i] <= op->dkey.x)))
                    continue;
            }
            if (i > start) {
                struct gfx2_rect run = {clip.x + start, y, i - start, 1};
                rc = row(dst, &ex->dv, 1, run.x, y, run.w, band + start);
                if (rc) return rc;
                if (dst && sparse) changed->rect(changed->ctx, &run);
            }
            start = i + 1;
        }
    }
    if (dst && !sparse) changed->rect(changed->ctx, &clip);
    return 0;
}
