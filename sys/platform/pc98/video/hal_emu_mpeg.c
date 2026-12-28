#include "hal_emu.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"
#include "os32_gfx2_mpeg.h"
#include "kstring.h"

#define HE_MB_OFFSET (__builtin_offsetof(GFX2_MpegMacroblock, coeff) - sizeof(struct he_mpeg_block))
STATIC_ASSERT(HE_MB_OFFSET == 160, he_mpeg_offset);

static u32 fields(u32 pred)
{
    if (pred == GFX2_MPEG_PRED_INTRA) return 0;
    return pred == GFX2_MPEG_PRED_FRAME ? 1 : 2;
}

/* 半画素のまま動きの上下限と比べる。UV は Y の半分で内側に丸まる。 */
static bool taps_ok(const GFX2_MpegMacroblock *m)
{
    u32 n = fields(m->pred);
    bool dual = m->pred == GFX2_MPEG_PRED_DUAL_PRIME;
    for (u32 k = 0; k < n; ++k) {
        int x = 32 * m->mbx, y = 32 * m->mby / n;
        for (u32 i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &m->tap[k][i];
            if (!t->ref && i && !dual) continue;
            if (!t->ref || t->ref > 2 || !m->src[t->ref - 1].fmt ||
                t->parity >= n || (dual && t->parity != (k ^ i)) ||
                t->dx < -x || t->dx > (int)(2 * (m->dst.w - 16)) - x ||
                t->dy < -y || t->dy > (int)(2 * (m->dst.h - 16) / n) - y)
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

    /* 面の組と寸法は中核が束全体で一致を確認済み。 */
    const GFX2_MpegMacroblock *first = (const void *)p;
    const GFX2_VideoFrame *d = &first->dst;
    if (d->fmt != GFX2_VIDEO_FMT_NV12 || d->w > HE_MB_MAX || d->h > HE_MB_MAX)
        return OS32_ERR_NOSYS;
    for (u32 i = 0; i < 2; ++i) {
        const GFX2_VideoFrame *f = &first->src[i];
        if (f->fmt && (f->p[0].sid == d->p[0].sid || f->p[1].sid == d->p[1].sid))
            return OS32_ERR_NOSYS;
    }
    for (; p; p = gfx2_ext_next(x, p)) {
        const GFX2_MpegMacroblock *m = (const void *)p;
        if (p->code != GFX2_EXT_MPEG_BLOCK || m->picture != GFX2_MPEG_PICTURE_FRAME ||
            m->dct > GFX2_MPEG_DCT_FIELD || m->pred == GFX2_MPEG_PRED_SPLIT16X8 ||
            m->pred > GFX2_MPEG_PRED_DUAL_PRIME ||
            (m->stage != GFX2_MPEG_STAGE_DEQUANT && m->stage != GFX2_MPEG_STAGE_ZERO) ||
            (m->stage == GFX2_MPEG_STAGE_ZERO) != !m->cbp ||
            (!m->pred && m->cbp != 63) || !taps_ok(m))
            return OS32_ERR_NOSYS;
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

int he_mpeg_emit(const struct gfx2_exec *ex)
{
    const struct gfx2_ext *x = ex->ext;
    const GFX2_ExtHeader *p = NULL;
    while ((p = gfx2_ext_next(x, p))) {
        const GFX2_MpegMacroblock *m = (const void *)p;
        struct he_mpeg_block b = {
            .version = HE_VIDEO_VERSION, .bytes = p->bytes - HE_MB_OFFSET,
            .width = m->dst.w, .height = m->dst.h, .dst = frame(x, &m->dst),
            .mbx = m->mbx, .mby = m->mby, .picture = m->picture, .dct = m->dct,
            .pred = m->pred, .stage = m->stage, .cbp = m->cbp
        };
        for (u32 k = 0; k < fields(m->pred); ++k) {
            for (u32 i = 0; i < 2; ++i) {
                const GFX2_MpegTap *t = &m->tap[k][i];
                if (!t->ref) continue;
                b.tap[k][i] = (struct he_tap){t->ref, t->parity, t->dx, t->dy};
                b.src[t->ref - 1] = frame(x, &m->src[t->ref - 1]);
            }
        }
        /* 中核が写した束の tap 後半と matrix を覆う。元の bytes と係数は残す。 */
        u8 *head = (u8 *)p + HE_MB_OFFSET;
        kmemcpy(head, &b, sizeof(b));
        int rc = he_send((struct he_cmd){.op = HE_MPEG_BLOCK, .src = V2P(head)});
        if (rc) return rc;
    }
    return 0;
}
