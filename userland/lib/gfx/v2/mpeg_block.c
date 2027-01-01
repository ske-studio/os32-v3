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

int old_idct_fast(const short in[64], short out[64]);
int old_flat_fast(int dc, int tail, short out[64]);
static void residual_body(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b, const u32 *level, short residual[64])
{
    if (mbox_v && mpeg_residual_fast(head, c, b, level, residual)) return;
    u32 words[65];
    int intra = c->pred ? 0 : 8 >> head->dc_precision;
    u32 n = mpeg_iq_words(head->matrix[!intra], c->scale, intra,
                          head->flags & GFX2_MPEG_HEAD_MPEG1, level, c->n[b], words);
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
        return;
    }

    short coeff[64] __attribute__((aligned(16))) = {0};
    for (u32 i = 0; i < n; ++i)
        coeff[(words[i] >> 1) & 63] = (int)words[i] >> 16;
    if (intra) coeff[0] += 1024;
    if (!old_idct_fast(coeff, residual)) mpeg_idct(coeff, residual);
}

/* 前景で 1 枚ずつ、帯の間も同じ面を使う。 */
static GX *owner;
static struct mpeg_view views[3][3];
static u32 ids[9], count;

void mpeg_cpu_end(void)
{
    while (count) {
        u32 sid = ids[--count];
        (void)GX_CALL(owner, unlock, sid);
    }
}

unsigned long long mbox_res[3][2], mbox_cpu[3][2];
u32 mbox_pic[3][2], mbox_blk[3][2], mbox_v, mbox_type;
void mpeg_residual(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b, const u32 *level, short residual[64])
{
    u32 tb = mbox_tb();
    residual_body(head, c, b, level, residual);
    mbox_res[mbox_type][mbox_v] += mbox_tb() - tb;
    mbox_blk[mbox_type][mbox_v]++;
}

static int open_views(GX *g, const GFX2_MpegHead *head)
{
    const GFX2_VideoFrame *frames[3] = {&head->dst};
    for (int i = 0; i < 2; ++i)
        if (head->src[i].fmt) frames[i+1] = &head->src[i];
    int rc = describe(g, frames);
    if (rc) return rc;
    struct mpeg_view locked[9];
    owner = g;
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
    return 0;
done:
    mpeg_cpu_end();
    return rc;
}

static int current_adapter(GX *g)
{
    int rc = gx_live(g);
    if (rc) return rc;
    u32 now;
    rc = GX_CALL(g, adapter_gen, g->a, &now);
    if (rc < 0) return rc;
    if (now != g->ag) return OS32_ERR_STALE;
    return 0;
}

int mpeg_cpu_begin(GX *g, const GFX2_MpegHead *head)
{
    int rc = current_adapter(g);
    if (rc) return rc;
    rc = mpeg_picture(head);
    if (rc) return rc;
    rc = gx_sync(g);
    return rc ? rc : open_views(g, head);
}

const u32 *mpeg_cpu_run(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level)
{
    return mpeg_cpu(head, mb, n, level, views);
}

static u32 routes = 3;

void gfx2_mpeg_route(unsigned long allow)
{
    routes = allow & 3;
}

int gfx2_mpeg_items(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb,
                    unsigned long n, const unsigned long *level)
{
    int rc = current_adapter(g);
    if (rc) return rc;
    if (!n) return GFX2_HOW_SW;
    if (!head || !mb) return OS32_ERR_INVAL;
    rc = mpeg_picture(head);
    if (rc) return rc;
    u32 cols = head->dst.w / 16, rows = head->dst.h / (head->picture ? 32 : 16);
    int full = head->dst.fmt == GFX2_VIDEO_FMT_NV12 && n == cols * rows, out = 0;
    for (u32 i = 0; i < n; ++i) {
        if (!level && mb[i].cbp) return OS32_ERR_INVAL;
        rc = mpeg_shape(head, &mb[i]);
        if (rc < 0) return rc;
        out |= rc;
        full &= mb[i].mby * cols + mb[i].mbx == i;
    }
    rc = gx_sync(g);
    if (rc) return rc;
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
    rc = open_views(g, head);
    if (rc) return rc;
    mpeg_cpu_run(head, mb, n, level);
    mpeg_cpu_end();
    return GFX2_HOW_SW;
}
