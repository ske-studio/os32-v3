#include "mpeg_int.h"
#include "os32_gfx2_3d.h"
#include <stdlib.h>
#include <string.h>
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

void mpeg_residual(const GFX2_MpegMacroblock *c, u32 b, const short *coeff, short residual[64])
{
    short iq[64];
    if (c->stage == GFX2_MPEG_STAGE_LEVEL) {
        if (!mpeg_iq_fast(c, b, coeff, iq)) mpeg_iq(c, b, coeff, iq);
        coeff = iq;
    }
    if (mpeg_idct_dc(coeff, residual)) return;
    if (!mpeg_idct_fast(coeff, residual)) mpeg_idct(coeff, residual);
}

static void restore(const struct mpeg_plan *plan, u32 b, const short *coeff)
{
    const GFX2_MpegMacroblock *c = plan->cmd;
    const struct mpeg_view *dst = &plan->dst;
    short residual[64] = {0};
    if (coeff) mpeg_residual(c, b, coeff, residual);

    u32 x0 = b < 4 ? 16 * c->mbx + (b & 1) * 8 : 8 * c->mbx;
    u32 y0 = plan->rows * c->mby;
    for (u32 j = 0; j < 8; ++j) {
        u32 y = y0 + (b < 4 ? (b / 2) * 8 : 0) + j;
        if (c->picture) y = 2 * y + c->picture - 1;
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

static void decode(const GFX2_MpegMacroblock *c, struct mpeg_view views[3][3])
{
    unsigned next = 0;
    for (u32 comp = 0; comp < 3; ++comp) {
        u32 plane = comp;
        if (comp && c->dst.fmt == GFX2_VIDEO_FMT_NV12) plane = 1;
        if (comp && c->dst.fmt == GFX2_VIDEO_FMT_YV12) plane = 3 - comp;
        struct mpeg_plan plan = {.cmd=c, .dst=views[0][plane], .rows=comp ? 8 : 16};
        if (plan.dst.step == 2) plan.dst.byte = comp - 1;
        for (u32 k = 0; k < mpeg_parts(c); ++k) {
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
        for (u32 b = comp ? comp + 3 : 0; b < 4 + comp; ++b)
            restore(&plan, b, c->cbp & (32u >> b) ? c->coeff[next++] : NULL);
    }
}

static int execute(GX *g, const GFX2_MpegMacroblock *const *mb, u32 n)
{
    const GFX2_VideoFrame *frames[3] = {&mb[0]->dst};
    for (int i = 0; i < 2; ++i)
        if (mb[0]->src[i].fmt) frames[i+1] = &mb[0]->src[i];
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
    for (u32 i = 0; i < n; ++i) decode(mb[i], views);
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

static int mpeg_full(const GFX2_MpegMacroblock *const *mb, u32 n)
{
    const GFX2_MpegMacroblock *first = mb[0];
    u32 cols = first->dst.w / 16;
    u32 rows = first->dst.h / (first->picture ? 32 : 16);
    if (first->dst.fmt != GFX2_VIDEO_FMT_NV12 || n != cols * rows) return 0;
    for (u32 i = 0; i < n; ++i)
        if (mb[i]->mbx != i % cols || mb[i]->mby != i / cols) return 0;
    return 1;
}

int gfx2_mpeg_macroblocks(GX *g, const GFX2_MpegMacroblock *const *mb, unsigned long n)
{
    static GFX2_ExtList *list;
    int rc = gx_live(g);
    if (rc) return rc;
    if (!mb) return OS32_ERR_INVAL;
    u32 now;
    rc = GX_CALL(g, adapter_gen, g->a, &now);
    if (rc < 0) return rc;
    if (now != g->ag) return OS32_ERR_STALE;
    if (!n) return GFX2_HOW_SW;
    if (!mb[0]) return OS32_ERR_INVAL;
    rc = mpeg_picture(mb[0]);
    if (rc) return rc;
    for (u32 i = 0; i < n; ++i) {
        rc = mpeg_shape(mb[i], mb[0]);
        if (rc) return rc;
    }
    rc = gx_sync(g);
    if (rc) return rc;
    if (!(routes & 1)) goto picture;
    if (!list) list = malloc(65536);
    if (!list) return OS32_ERR_NOSPC;
    for (u32 i = 0; i < n;) {
        u32 start = i;
        *list = (GFX2_ExtList){{GFX2_EXT_LIST, sizeof(*list)}, 0};
        while (i < n && list->h.bytes + mb[i]->h.bytes <= 65536) {
            const GFX2_MpegMacroblock *c = mb[i++];
            GFX2_MpegMacroblock *out = (void *)((u8 *)list + list->h.bytes);
            memcpy(out, c, c->stage == GFX2_MPEG_STAGE_LEVEL ? __builtin_offsetof(GFX2_MpegMacroblock, coeff) : c->h.bytes);
            list->h.bytes += c->h.bytes;
            if (c->stage != GFX2_MPEG_STAGE_LEVEL) continue;
            unsigned j = 0;
            for (unsigned b = 0; b < 6; ++b) {
                if (!(c->cbp & (32u >> b))) continue;
                if (!mpeg_iq_fast(c, b, c->coeff[j], out->coeff[j]))
                    mpeg_iq(c, b, c->coeff[j], out->coeff[j]);
                ++j;
            }
            out->stage = GFX2_MPEG_STAGE_DEQUANT;
        }
        rc = GX_CALL(g, extended, g->a, g->ag, &list->h);
        if (rc == OS32_ERR_NOSYS) {
            if (!start) goto picture;
            return execute(g, mb + start, n - start);
        }
        if (rc) return rc;
    }
    return GFX2_HOW_HW;

picture:
    if ((routes & 2) && mpeg_full(mb, n)) {
        rc = mpeg_planes(g, mb, n);
        if (!rc) return GFX2_HOW_HW;
        if (rc != OS32_ERR_NOSYS) return rc;
    }
    return execute(g, mb, n);
}
