#include "hal_emu.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"
#include "os32_gfx2_mpeg.h"
#include "kstring.h"

enum { HE_STAGE_DEQUANT = 1, HE_STAGE_ZERO = 2 };

static u32 fields(u32 pred)
{
    if (pred == GFX2_MPEG_PRED_INTRA) return 0;
    return pred == GFX2_MPEG_PRED_FRAME ? 1 : 2;
}

/* 半画素のまま動きの上下限と比べる。UV は Y の半分で内側に丸まる。 */
static bool taps_ok(const GFX2_VideoFrame *dst, const GFX2_VideoFrame src[2],
                    u32 mbx, u32 mby, u32 pred, const GFX2_MpegTap tap[2][2])
{
    u32 n = fields(pred);
    bool dual = pred == GFX2_MPEG_PRED_DUAL_PRIME;
    for (u32 k = 0; k < n; ++k) {
        int x = 32 * mbx, y = 32 * mby / n;
        for (u32 i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &tap[k][i];
            if (!t->ref && i && !dual) continue;
            if (!t->ref || t->ref > 2 || !src[t->ref - 1].fmt ||
                t->parity >= n || (dual && t->parity != (k ^ i)) ||
                t->dx < -x || t->dx > (int)(2 * (dst->w - 16)) - x ||
                t->dy < -y || t->dy > (int)(2 * (dst->h - 16) / n) - y)
                return false;
        }
    }
    return true;
}

int he_mpeg_check(const struct gfx2_exec *ex)
{
    const struct gfx2_ext *x = ex->ext;
    const GFX2_ExtHeader *p = gfx2_ext_next(x, NULL);
    if (!p || p->code != GFX2_EXT_MPEG_BLOCK) return OS32_ERR_NOSYS;

    const GFX2_MpegRun *run = (const void *)p;
    const GFX2_VideoFrame *d = &run->dst, *src = run->src;
    if (d->fmt != GFX2_VIDEO_FMT_NV12 || d->w > HE_MB_MAX || d->h > HE_MB_MAX)
        return OS32_ERR_NOSYS;
    for (u32 i = 0; i < 2; ++i) {
        const GFX2_VideoFrame *f = &src[i];
        if (f->fmt && (f->p[0].sid == d->p[0].sid || f->p[1].sid == d->p[1].sid))
            return OS32_ERR_NOSYS;
    }
    if (run->picture != GFX2_MPEG_PICTURE_FRAME) return OS32_ERR_NOSYS;
    if (!run->count) return 0;
    const GFX2_MpegItem *it = (const void *)x->ref[run->data.sid - 1].kva;
    for (u32 i = 0; i < run->count; ++i, it = gfx2_mpeg_item_next(it)) {
        if (it->pred == GFX2_MPEG_PRED_SPLIT16X8 ||
            !taps_ok(d, src, it->mbx, it->mby, it->pred, it->tap)) return OS32_ERR_NOSYS;
    }
    return 0;
}

static struct he_nv12 frame(const struct gfx2_ext *x, const GFX2_VideoFrame *f)
{
    const struct gfx2_surf *y = gfx2_ext_surf(x, f->p[0].sid);
    const struct gfx2_surf *uv = gfx2_ext_surf(x, f->p[1].sid);
    return (struct he_nv12){
        .y = {he_surf_pa(y), y->pitch, (f->h - 1) * y->pitch + f->w},
        .uv = {he_surf_pa(uv), uv->pitch, (f->h / 2 - 1) * uv->pitch + f->w}
    };
}

static void set_taps(struct he_mpeg_block *b, const struct gfx2_ext *x,
                     const GFX2_VideoFrame src[2], const GFX2_MpegTap tap[2][2])
{
    for (u32 k = 0; k < fields(b->pred); ++k) {
        for (u32 i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &tap[k][i];
            if (!t->ref) continue;
            b->tap[k][i] = (struct he_tap){t->ref, t->parity, t->dx, t->dy};
            b->src[t->ref - 1] = frame(x, &src[t->ref - 1]);
        }
    }
}

static int emit_run(const struct gfx2_ext *x, const GFX2_MpegRun *m)
{
    static struct {
        struct he_mpeg_block head;
        short coeff[6][64];
    } block;
    const GFX2_MpegItem *it = (const void *)x->ref[m->data.sid - 1].kva;
    for (u32 i = 0; i < m->count; ++i, it = gfx2_mpeg_item_next(it)) {
        block.head = (struct he_mpeg_block){
            .version = HE_VIDEO_VERSION, .bytes = sizeof(block.head),
            .width = m->dst.w, .height = m->dst.h, .dst = frame(x, &m->dst),
            .mbx = it->mbx, .mby = it->mby, .picture = m->picture, .dct = it->dct,
            .pred = it->pred, .cbp = it->cbp,
            .stage = it->cbp ? HE_STAGE_DEQUANT : HE_STAGE_ZERO
        };
        set_taps(&block.head, x, m->src, it->tap);
        const u32 *in = (const void *)(it + 1);
        unsigned packed = 0;
        for (unsigned b = 0; b < 6; ++b) {
            if (!it->n[b]) continue;
            short *coeff = block.coeff[packed++];
            kmemset(coeff, 0, sizeof(block.coeff[0]));
            for (unsigned j = 0; j < it->n[b]; ++j) {
                u32 word = *in++;
                coeff[(word >> 1) & 63] = (short)(word >> 16);
            }
            block.head.bytes += sizeof(block.coeff[0]);
        }
        int rc = he_send((struct he_cmd){.op = HE_MPEG_BLOCK, .src = V2P(&block)});
        if (rc) return rc;
    }
    return 0;
}

int he_mpeg_emit(const struct gfx2_exec *ex)
{
    const struct gfx2_ext *x = ex->ext;
    return emit_run(x, (const void *)gfx2_ext_next(x, NULL));
}
