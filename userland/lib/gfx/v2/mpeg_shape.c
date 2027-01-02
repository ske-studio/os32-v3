#include "mpeg_int.h"
#include <stdint.h>

static int valid_frame(const GFX2_VideoFrame *f)
{
    if (f->fmt < 1 || f->fmt > 5 || !f->w || f->w > 65535 || !f->h || f->h > 65535)
        return 0;
    unsigned planes = f->fmt <= 2 ? 1 : f->fmt == 5 ? 2 : 3;
    for (unsigned i = 0; i < 3; ++i) {
        if (i >= planes) {
            if (f->p[i].sid || f->p[i].gen) return 0;
        } else {
            if (!f->p[i].sid) return 0;
            for (unsigned j = 0; j < i; ++j)
                if (f->p[i].sid == f->p[j].sid) return 0;
        }
    }
    return 1;
}

static int same_frame(const GFX2_VideoFrame *a, const GFX2_VideoFrame *b)
{
    if (a->fmt != b->fmt || a->w != b->w || a->h != b->h) return 0;
    for (int i = 0; i < 3; ++i)
        if (a->p[i].sid != b->p[i].sid || a->p[i].gen != b->p[i].gen) return 0;
    return 1;
}

static int valid_overlap(const GFX2_VideoFrame *dst, const GFX2_VideoFrame *src,
                         int opposite)
{
    int shared = 0;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            if (dst->p[i].sid && dst->p[i].sid == src->p[j].sid) shared = 1;
    }
    return !shared || (opposite && same_frame(dst, src));
}

int mpeg_picture(const GFX2_MpegHead *c)
{
    const GFX2_VideoFrame *d = &c->dst;
    if (c->dc_precision > 3 || !valid_frame(d)) return OS32_ERR_INVAL;
    if (d->fmt <= 2) return OS32_ERR_NOSYS;
    if ((d->w | d->h) & 15 || c->picture > 2 || (c->picture && (d->h & 31)))
        return OS32_ERR_INVAL;
    for (int i = 0; i < 2; ++i) {
        const GFX2_VideoFrame *f = &c->src[i];
        if (!f->fmt) continue;
        if (f->fmt != d->fmt || f->w != d->w || f->h != d->h ||
            !valid_frame(f) || !valid_overlap(d, f, c->picture)) return OS32_ERR_INVAL;
    }
    return 0;
}

static int inside(int origin, int delta, int size, int limit)
{
    int start = origin + (delta & ~1) / 2;
    return start >= 0 && start + size + (delta & 1) <= limit;
}

int mpeg_shape(const GFX2_MpegHead *head, const GFX2_MpegItem *c)
{
    if (c->cbp > 63) return OS32_ERR_INVAL;
    if (!c->cbp || c->cbp == 63) {
        uint32_t a, b;
        __builtin_memcpy(&a, c->n, 4);
        __builtin_memcpy(&b, c->n + 2, 4);
        if (!c->cbp) {
            if (a | b) return OS32_ERR_INVAL;
        } else {
            /* 上位を除いて足すと桁上がりは隣に届かない。+63 で 65 以上、+127 で非 0。 */
            uint32_t x = a & 0x7f7f7f7fu, y = b & 0x7f7f7f7fu;
            uint32_t large = a | b | (x + 0x3f3f3f3fu) | (y + 0x3f3f3f3fu);
            uint32_t present = (x + 0x7f7f7f7fu) & (y + 0x7f7f7f7fu);
            if ((large | ~present) & 0x80808080u) return OS32_ERR_INVAL;
        }
    } else {
        for (u32 b = 0; b < 6; ++b)
            if (c->n[b] > 64 || !!c->n[b] != !!(c->cbp & (32u >> b)))
                return OS32_ERR_INVAL;
    }
    if (c->mbx >= head->dst.w / 16 || c->mby >= head->dst.h / (head->picture ? 32 : 16) ||
        c->dct > 1 || (head->picture && !c->dct) || c->pred > 4 ||
        (c->pred == GFX2_MPEG_PRED_FRAME && head->picture) ||
        (c->pred == GFX2_MPEG_PRED_SPLIT16X8 && !head->picture) ||
        (!c->pred && c->cbp != 63))
        return OS32_ERR_INVAL;
    if (c->cbp) {
        u32 s = c->scale;
        if (!((s && s <= 7) || (s && s <= 62 && !(s & 1)) ||
              (s >= 64 && s <= 112 && !(s & 7)))) return OS32_ERR_INVAL;
    }
    int dual = c->pred == GFX2_MPEG_PRED_DUAL_PRIME;
    int out = 0;
    int split = c->pred == GFX2_MPEG_PRED_SPLIT16X8;
    int field = c->pred != GFX2_MPEG_PRED_FRAME;
    int rows = field && !head->picture ? 8 : 16;
    for (u32 k = 0; k < mpeg_parts(head, c); ++k) {
        u32 own = head->picture ? head->picture - 1 : k;
        for (u32 i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &c->tap[k][i];
            if (!t->ref) {
                if (!i || dual) return OS32_ERR_INVAL;
                continue;
            }
            if (t->ref > 2 || t->parity > 1 || !head->src[t->ref - 1].fmt ||
                (c->pred == GFX2_MPEG_PRED_FRAME && t->parity) ||
                (dual && t->parity != (own ^ i)) ||
                (head->src[t->ref - 1].p[0].sid == head->dst.p[0].sid && t->parity == own))
                return OS32_ERR_INVAL;
            out |= !inside(16*c->mbx, t->dx, 16, head->dst.w) ||
                   !inside(rows*c->mby + (split ? 8*k : 0), t->dy,
                           split ? 8 : rows, head->dst.h >> field);
        }
    }
    return out;
}
