#include "mpeg_int.h"
#include "lib/gfx2_video.h"

unsigned long long mbox_t[3][4][MB_N];
u32 mbox_pic[3][4], mbox_v, mbox_type, mbox_calls[3][4], mbox_blk[3][3];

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
    u32 words[65], tb = mbox_tb();
    int intra = c->pred ? 0 : 8 >> head->dc_precision;
    u32 n = mpeg_iq_words(head->matrix[!intra], c->scale, intra,
                          head->flags & GFX2_MPEG_HEAD_MPEG1, level, c->n[b], words);
    MBOX(MB_IQ, tb);
    mbox_blk[mbox_type][0]++;
    mbox_blk[mbox_type][1] += n;
    tb = mbox_tb();
    /* 端数合わせで直流だけの block にも位置 63 の語が残る。 */
    int dc = 0, tail = 0;
    u32 i = 0;
    for (; i < n; ++i) {
        u32 pos = (words[i] >> 1) & 63;
        int value = (int)words[i] >> 16;
        if (!pos) dc = value;
        else if (pos == 63) tail = value;
        else break;
    }
    if (i == n && tail >= -2 && tail <= 2) {
        mpeg_idct_flat(dc + (intra ? 1024 : 0), tail, residual);
        mbox_blk[mbox_type][2]++;
        MBOX(MB_FLAT, tb);
        return;
    }

    short coeff[64] __attribute__((aligned(16))) = {0};
    for (u32 i = 0; i < n; ++i)
        coeff[(words[i] >> 1) & 63] = (int)words[i] >> 16;
    if (intra) coeff[0] += 1024;
    if (!mpeg_idct_fast(coeff, residual)) mpeg_idct(coeff, residual);
    MBOX(MB_IDCT, tb);
}

static int execute(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level)
{
    const GFX2_VideoFrame *frames[3] = {&head->dst};
    for (int i = 0; i < 2; ++i)
        if (head->src[i].fmt) frames[i+1] = &head->src[i];
    u32 tb = mbox_tb();
    int rc = describe(g, frames);
    MBOX(MB_DESC, tb);
    if (rc) return rc;
    tb = mbox_tb();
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
                                               p && v->fmt == GFX2_VIDEO_FMT_NV12 ? 2 : 1};
            }
            views[f][p] = locked[j];
        }
    }
    MBOX(MB_LOCK, tb);
    tb = mbox_tb();
    mpeg_cpu(head, mb, n, level, views);
    MBOX(MB_CPU, tb);
    rc = GFX2_HOW_SW;
done:
    tb = mbox_tb();
    while (count) {
        u32 sid = ids[--count];
        (void)GX_CALL(g, unlock, sid);
    }
    MBOX(MB_UNLOCK, tb);
    return rc;
}

static u32 routes = 3;

void gfx2_mpeg_route(unsigned long allow)
{
    routes = allow & 3;
}

int gfx2_mpeg_items(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb,
                    unsigned long n, const unsigned long *level)
{
    u32 tb0 = mbox_tb(), tb = tb0;
    if (n && !mb[0].mbx && !mb[0].mby) {
        mbox_type = !!head->src[0].fmt + !!head->src[1].fmt;
        mbox_pic[mbox_type][mbox_v]++;
    }
    mbox_calls[mbox_type][mbox_v]++;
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
    MBOX(MB_PRE, tb);
    tb = mbox_tb();
    u32 cols = head->dst.w / 16, rows = head->dst.h / (head->picture ? 32 : 16);
    int full = head->dst.fmt == GFX2_VIDEO_FMT_NV12 && n == cols * rows, out = 0;
    for (u32 i = 0; i < n; ++i) {
        if (!level && mb[i].cbp) return OS32_ERR_INVAL;
        rc = mpeg_shape(head, &mb[i]);
        if (rc < 0) return rc;
        out |= rc;
        full &= mb[i].mby * cols + mb[i].mbx == i;
    }
    MBOX(MB_SHAPE, tb);
    tb = mbox_tb();
    rc = gx_sync(g);
    if (rc) return rc;
    MBOX(MB_SYNC, tb);
    tb = mbox_tb();
    if (!out && (routes & 1)) {
        rc = mpeg_run(g, head, mb, n, level);
        if (!rc) return GFX2_HOW_HW;
        if (rc != OS32_ERR_NOSYS) return rc;
    }
    if (!out && (routes & 2) && full) {
        rc = mpeg_planes(g, head, mb, n, level);
        if (!rc) return GFX2_HOW_HW;
        if (rc != OS32_ERR_NOSYS) return rc;
    }
    MBOX(MB_RUN, tb);
    rc = execute(g, head, mb, n, level);
    MBOX(MB_ITEMS, tb0);
    return rc;
}
