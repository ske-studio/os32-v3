#include "mpeg_int.h"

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

static int valid_coeff(const Block *c)
{
    if (c->stage == GFX2_MPEG_STAGE_LEVEL) {
        u32 s = c->scale;
        if (!((s && s <= 7) || (s && s <= 62 && !(s & 1)) ||
              (s >= 64 && s <= 112 && !(s & 7)))) return 0;
        if (!c->pred && c->coeff[0] < 0) return 0;
        for (int i = 0; i < 64; ++i)
            if (!c->matrix[i] || c->coeff[i] < -2047 || c->coeff[i] > 2047) return 0;
        return 1;
    }
    if (c->scale) return 0;
    int sum = 0;
    for (int i = 0; i < 64; ++i) {
        int v = c->coeff[i];
        if (c->matrix[i] || v < -2048 || v > 2047) return 0;
        if (c->stage == GFX2_MPEG_STAGE_ZERO && v) return 0;
        sum += v;
    }
    return c->stage == GFX2_MPEG_STAGE_ZERO || sum % 2 != 0;
}

static void partitions(const Block *c, struct mpeg_shape *s)
{
    int half_height = c->component && c->dst.fmt >= 3;
    s->nw = c->component ? 8 : 16;
    s->nh = half_height ? 8 : 16;
    s->cw = c->component ? (c->dst.w + 1) / 2 : c->dst.w;
    s->ch = half_height ? (c->dst.h + 1) / 2 : c->dst.h;
    u32 x = s->nw * c->mbx + (c->block % 2) * 8;
    if (x >= s->cw) return;
    u32 width = s->cw - x < 8 ? s->cw - x : 8;
    u32 y0 = s->nh * c->mby;
    for (u32 j = 0; j < 8; ++j) {
        u32 row = (c->block / 2) * 8 + j;
        u32 y = y0 + row;
        if (c->picture) y = 2 * y + c->picture - 1;
        else if (!c->component && c->dct) y = y0 + 2 * j + c->block / 2;
        if (y >= s->ch) continue;
        s->count += width;
        if (!c->pred) continue;
        u32 k = 0;
        if (c->pred == GFX2_MPEG_PRED_SPLIT16X8) k = row >= s->nh / 2;
        else if (!c->picture && c->pred != GFX2_MPEG_PRED_FRAME) k = y % 2;
        s->need |= 1u << k;
    }
}

/* Dimensions and format already match. Shared sids require identical refs. */
static int valid_overlap(const GFX2_VideoFrame *dst, const GFX2_VideoFrame *src,
                         int opposite)
{
    int shared = 0, same = 1;
    for (int i = 0; i < 3; ++i) {
        if (dst->p[i].sid != src->p[i].sid || dst->p[i].gen != src->p[i].gen)
            same = 0;
        for (int j = 0; j < 3; ++j)
            if (dst->p[i].sid && dst->p[i].sid == src->p[j].sid) shared = 1;
    }
    return !shared || (same && opposite);
}

static int valid_taps(const Block *c, struct mpeg_shape *s)
{
    int dual = c->pred == GFX2_MPEG_PRED_DUAL_PRIME;
    u32 same_parity = 0;
    for (u32 k = 0; k < 2; ++k) {
        int needed = s->need & (1u << k);
        for (u32 i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &c->tap[k][i];
            if (!t->ref) {
                if ((needed && (!i || dual)) || t->parity || t->dx || t->dy) return 0;
                continue;
            }
            if (!needed || t->ref > 2 || t->parity > 1 ||
                t->dx < -32768 || t->dx > 32767 || t->dy < -32768 || t->dy > 32767)
                return 0;
            if (c->pred == GFX2_MPEG_PRED_FRAME && t->parity) return 0;
            if (s->ch <= t->parity) return 0;
            u32 parity = c->picture ? c->picture - 1 : k;
            if (dual && t->parity != (parity ^ i)) return 0;
            u32 bit = 1u << (t->ref - 1);
            s->use_src |= bit;
            if (t->parity == parity) same_parity |= bit;
        }
    }
    for (int i = 0; i < 2; ++i) {
        const GFX2_VideoFrame *f = &c->src[i];
        if (s->use_src & (1u << i)) {
            if (f->fmt != c->dst.fmt || f->w != c->dst.w || f->h != c->dst.h ||
                !valid_frame(f)) return 0;
        } else {
            if (f->fmt || f->w || f->h) return 0;
            for (int j = 0; j < 3; ++j)
                if (f->p[j].sid || f->p[j].gen) return 0;
        }
    }
    for (int i = 0; i < 2; ++i)
        if ((s->use_src & (1u << i)) &&
            !valid_overlap(&c->dst, &c->src[i], c->picture && !(same_parity & (1u << i))))
            return 0;
    return 1;
}

int mpeg_shape(const Block *c, struct mpeg_shape *out)
{
    if (c->h.code != GFX2_EXT_MPEG_BLOCK || c->h.bytes != sizeof(*c) || c->check > 1)
        return OS32_ERR_INVAL;
    if (!valid_frame(&c->dst)) return OS32_ERR_INVAL;
    if (c->component > 2 || c->block > (c->component ? 0 : 3) ||
        c->picture > 2 || c->dct > 1 || (c->picture && !c->dct) ||
        c->pred > 4 || c->stage > 2 ||
        (c->pred == GFX2_MPEG_PRED_FRAME && c->picture) ||
        (c->pred == GFX2_MPEG_PRED_SPLIT16X8 && !c->picture) ||
        (c->stage == GFX2_MPEG_STAGE_ZERO && !c->pred)) return OS32_ERR_INVAL;
    u32 h = c->dst.h;
    if (c->picture) h = (h + 2 - c->picture) / 2;
    if (c->mbx >= (c->dst.w + 15) / 16 || c->mby >= (h + 15) / 16)
        return OS32_ERR_INVAL;
    if (!valid_coeff(c)) return OS32_ERR_INVAL;
    *out = (struct mpeg_shape){0};
    partitions(c, out);
    return valid_taps(c, out) ? 0 : OS32_ERR_INVAL;
}
