#include "mpeg_int.h"
#include "lib/gfx2_video.h"

static int describe(GX *g, const GFX2_VideoFrame *frames[3])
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
            if ((d->usage & GFX2_USE_SCANOUT))
                return OS32_ERR_NOSYS;
        }
    }
    return 0;
}

void mpeg_residual(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b, const u32 *level, short residual[64])
{
    u32 words[65];
    int intra = c->pred ? 0 : 8 >> head->dc_precision;
    u32 n = mpeg_iq_words(head->matrix[!intra], c->scale, intra, level, c->n[b], words);
    short coeff[64] = {0};
    for (u32 i = 0; i < n; ++i)
        coeff[(words[i] >> 1) & 63] = (int)words[i] >> 16;
    if (mpeg_idct_dc(coeff, residual)) return;
    if (!mpeg_idct_fast(coeff, residual)) mpeg_idct(coeff, residual);
}

static void restore(const struct mpeg_plan *plan, u32 b, const u32 *level)
{
    const GFX2_MpegItem *c = plan->item;
    const struct mpeg_view *dst = &plan->dst;
    short residual[64] = {0};
    if (c->n[b]) mpeg_residual(plan->head, c, b, level, residual);

    u32 x0 = b < 4 ? 16 * c->mbx + (b & 1) * 8 : 8 * c->mbx;
    u32 y0 = plan->rows * c->mby;
    for (u32 j = 0; j < 8; ++j) {
        u32 y = y0 + (b < 4 ? (b / 2) * 8 : 0) + j;
        if (plan->head->picture) y = 2 * y + plan->head->picture - 1;
        else if (b < 4 && c->dct) y = y0 + 2 * j + b / 2;
        u8 *row = dst->base + y * dst->pitch;
        for (u32 i = 0; i < 8; ++i) {
            u32 x = x0 + i;
            int v = residual[j * 8 + i];
            if (c->pred) v += mpeg_predict(plan, x, y);
            row[x * dst->step + dst->byte] = v < 0 ? 0 : v > 255 ? 255 : v;
        }
    }
}

static const u32 *decode(const GFX2_MpegHead *head, const GFX2_MpegItem *c, const u32 *level, struct mpeg_view views[3][3])
{
    for (u32 comp = 0; comp < 3; ++comp) {
        u32 plane = comp;
        if (comp && head->dst.fmt == GFX2_VIDEO_FMT_NV12) plane = 1;
        if (comp && head->dst.fmt == GFX2_VIDEO_FMT_YV12) plane = 3 - comp;
        struct mpeg_plan plan = {.head=head, .item=c, .dst=views[0][plane], .rows=comp ? 8 : 16};
        if (plan.dst.step == 2) plan.dst.byte = comp - 1;
        for (u32 k = 0; k < mpeg_parts(head, c); ++k) {
            struct mpeg_part *part = &plan.part[k];
            for (int i = 0; i < 2; ++i) {
                const GFX2_MpegTap *t = &c->tap[k][i];
                if (!t->ref) continue;
                struct mpeg_view src = views[t->ref][plane];
                src.byte = plan.dst.byte;
                part->tap[part->count++] = (struct mpeg_tap){
                    src, t->parity, comp ? t->dx / 2 : t->dx, comp ? t->dy / 2 : t->dy
                };
            }
        }
        for (u32 b = comp ? comp + 3 : 0; b < 4 + comp; ++b) {
            restore(&plan, b, level);
            if (c->n[b]) level += c->n[b];
        }
    }
    return level;
}

static int execute(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level)
{
    const GFX2_VideoFrame *frames[3] = {&head->dst};
    for (int i = 0; i < 2; ++i)
        if (head->src[i].fmt) frames[i+1] = &head->src[i];
    int rc = describe(g, frames);
    if (rc) return rc;
    struct mpeg_view views[3][3], locked[9];
    u32 ids[9], count = 0;
    for (int f = 0; f < 3; ++f) {
        const GFX2_VideoFrame *v = frames[f];
        if (!v) continue;
        for (int p = 0; p < 3 && v->p[p].sid; ++p) {
            u32 sid = v->p[p].sid, j = 0;
            while (j < count && ids[j] != sid) ++j;
            if (j == count) {
                void *va;
                u32 pitch;
                rc = GX_CALL(g, lock, sid, f ? GFX2_LOCK_READONLY : 0, &va, &pitch);
                if (rc < 0) goto done;
                ids[count++] = sid;
                locked[j] = (struct mpeg_view){va, pitch, v->w >> !!p, v->h >> !!p,
                                               p && v->fmt == GFX2_VIDEO_FMT_NV12 ? 2 : 1, 0};
            }
            views[f][p] = locked[j];
        }
    }
    for (u32 i = 0; i < n; ++i) level = decode(head, &mb[i], level, views);
    rc = GFX2_HOW_SW;
done:
    while (count) {
        u32 sid = ids[--count];
        (void)GX_CALL(g, unlock, sid);
    }
    return rc;
}

static u32 routes = 3;

void gfx2_mpeg_route(unsigned long allow)
{
    routes = allow & 3;
}

static int mpeg_full(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n)
{
    u32 cols = head->dst.w / 16;
    u32 rows = head->dst.h / (head->picture ? 32 : 16);
    if (head->dst.fmt != GFX2_VIDEO_FMT_NV12 || n != cols * rows) return 0;
    for (u32 i = 0; i < n; ++i)
        if (mb[i].mbx != i % cols || mb[i].mby != i / cols) return 0;
    return 1;
}

int gfx2_mpeg_items(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb,
                    unsigned long n, const unsigned long *level)
{
    int rc = gx_live(g);
    if (rc) return rc;
    u32 now;
    rc = GX_CALL(g, adapter_gen, g->a, &now);
    if (rc < 0) return rc;
    if (now != g->ag) return OS32_ERR_STALE;
    if (!n) return GFX2_HOW_SW;
    if (!head || !mb) return OS32_ERR_INVAL;
    rc = mpeg_picture(head);
    if (rc) return rc;
    for (u32 i = 0; i < n; ++i) {
        if (!level && mb[i].cbp) return OS32_ERR_INVAL;
        rc = mpeg_shape(head, &mb[i]);
        if (rc) return rc;
    }
    rc = gx_sync(g);
    if (rc) return rc;
    if (routes & 1) {
        u32 done, used;
        rc = mpeg_run(g, head, mb, n, level, &done, &used);
        if (!rc) return GFX2_HOW_HW;
        if (rc != OS32_ERR_NOSYS) return rc;
        if (done) return execute(g, head, mb + done, n - done, used ? level + used : level);
    }
    if ((routes & 2) && mpeg_full(head, mb, n)) {
        rc = mpeg_planes(g, head, mb, n, level);
        if (!rc) return GFX2_HOW_HW;
        if (rc != OS32_ERR_NOSYS) return rc;
    }
    return execute(g, head, mb, n, level);
}
