#include "mpeg_int.h"
#include "lib/gfx2_video.h"

static int describe(GX *g, const GFX2_VideoFrame *frames[3], int *supported)
{
    struct gfx2_video_plane planes[3];
    const GFX2_VideoFrame *dst = frames[0];
    unsigned n = gfx2_video_planes(dst->fmt, dst->w, dst->h, planes);
    GFX2_SurfaceDesc seen[9];
    unsigned count = 0;
    for (int f = 0; f < 3; ++f) {
        if (!frames[f]) continue;
        for (unsigned i = 0; i < n; ++i) {
            GFX2_VideoRef ref = frames[f]->p[i];
            unsigned j = 0;
            while (j < count && seen[j].sid != ref.sid) ++j;
            GFX2_SurfaceDesc *d = &seen[j];
            if (j == count) {
                int rc = GX_CALL(g, surface_desc, ref.sid, d);
                if (rc < 0) return rc;
                ++count;
            }
            if (d->gen != ref.gen) return OS32_ERR_STALE;
            const struct gfx2_video_plane *p = &planes[i];
            if (d->fmt != p->fmt || d->w != p->w || d->h != p->h ||
                d->pitch < p->row_bytes || d->bytes < p->row_bytes ||
                p->h - 1 > (d->bytes - p->row_bytes) / d->pitch)
                return OS32_ERR_INVAL;
            if (d->pool != GFX2_POOL_SYSMEM || (d->usage & GFX2_USE_SCANOUT))
                *supported = 0;
        }
    }
    return 0;
}

static void restore(const struct mpeg_plan *plan, const struct mpeg_shape *sh)
{
    const Block *c = plan->cmd;
    const struct mpeg_view *dst = &plan->dst;
    short residual[64] = {0};
    if (c->stage == GFX2_MPEG_STAGE_LEVEL) {
        short coeff[64];
        mpeg_iq(c, coeff);
        mpeg_idct(coeff, residual);
    } else if (c->stage == GFX2_MPEG_STAGE_DEQUANT) {
        mpeg_idct(c->coeff, residual);
    }

    u32 x0 = sh->nw * c->mbx + (c->block % 2) * 8;
    u32 y0 = sh->nh * c->mby;
    for (u32 j = 0; j < 8; ++j) {
        u32 y = y0 + (c->block / 2) * 8 + j;
        if (c->picture) y = 2 * y + c->picture - 1;
        else if (!c->component && c->dct) y = y0 + 2 * j + c->block / 2;
        if (y >= dst->h) continue;
        u8 *row = dst->base + y * dst->pitch;
        for (u32 i = 0; i < 8 && x0 + i < dst->w; ++i) {
            u32 x = x0 + i;
            int v = residual[j * 8 + i];
            if (c->pred) v += mpeg_predict(plan, x, y);
            row[x * dst->step + dst->byte] = v < 0 ? 0 : v > 255 ? 255 : v;
        }
    }
}

static int execute(GX *g, const Block *c, const struct mpeg_shape *sh,
                   const GFX2_VideoFrame *frames[3])
{
    u32 plane = c->component;
    int uv = plane && c->dst.fmt == 5;
    if (uv) plane = 1;
    else if (plane && c->dst.fmt == 4) plane = 3 - plane;

    struct mpeg_view views[3];
    u32 locked[3], count = 0;
    int rc = gx_sync(g);
    if (rc) return rc;
    for (int f = 0; f < 3; ++f) {
        if (!frames[f]) continue;
        u32 sid = frames[f]->p[plane].sid;
        int j = 0;
        while (j < f && (!frames[j] || frames[j]->p[plane].sid != sid)) ++j;
        if (j < f) {
            views[f] = views[j];
            continue;
        }
        void *va;
        u32 pitch;
        rc = GX_CALL(g, lock, sid, f ? GFX2_LOCK_READONLY : 0, &va, &pitch);
        if (rc < 0) goto done;
        locked[count++] = sid;
        views[f] = (struct mpeg_view){va, pitch, sh->cw, sh->ch,
                                     uv ? 2 : 1, uv ? c->component - 1 : 0};
    }

    struct mpeg_plan plan = {.cmd=c, .dst=views[0], .rows=sh->nh};
    for (int k = 0; k < 2; ++k) {
        struct mpeg_part *part = &plan.part[k];
        for (int i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &c->tap[k][i];
            if (!t->ref) continue;
            part->tap[part->count++] = (struct mpeg_tap){
                views[t->ref], t->parity, t->dx, t->dy
            };
        }
    }
    restore(&plan, sh);
done:
    while (count) {
        u32 sid = locked[--count];
        (void)GX_CALL(g, unlock, sid);
    }
    return rc;
}

/* STUB(C5b): 消して gfx2_mpeg_macroblocks にする */
int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd)
{
    struct mpeg_shape sh;
    int rc = gx_live(g);
    if (rc) return rc;
    if (!cmd) return OS32_ERR_INVAL;
    u32 now;
    rc = GX_CALL(g, adapter_gen, g->a, &now);
    if (rc < 0) return rc;
    if (now != g->ag) return OS32_ERR_STALE;
    rc = mpeg_shape(cmd, &sh);
    if (rc) return rc;
    int unsupported = cmd->check ? GFX2_HOW_NOSUPPORT : OS32_ERR_NOSYS;
    if (cmd->dst.fmt <= 2) return unsupported;
    const GFX2_VideoFrame *frames[3] = {&cmd->dst};
    for (int i = 0; i < 2; ++i)
        if (sh.use_src & (1u << i)) frames[i + 1] = &cmd->src[i];
    int supported = 1;
    rc = describe(g, frames, &supported);
    if (rc) return rc;
    if (!supported) return unsupported;
    if (cmd->check) return GFX2_HOW_SW;
    if (!sh.count) return 0;
    return execute(g, cmd, &sh, frames);
}
