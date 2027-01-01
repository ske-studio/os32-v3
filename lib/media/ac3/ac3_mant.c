/* oxideav-ac3 v0.0.15 (c0e5a95) の audblk.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

typedef struct {
    const int *next;
    int left;
} Group;

static inline int dither(Ac3 *a)
{
    uint32_t x = a->seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    a->seed = x;
    return (int)((x * 0x9e3779b1u) >> 16) - 32768;
}

/* Align the next code to the sign bit. Only the tail needs a checked read. */
static inline uint32_t aligned_code(const Ac3 *a, int pos, int bits, int checked)
{
    if (checked) return (uint32_t)read_bits(a, pos, bits) << (32 - bits);
    return be32(a->data + (pos >> 3)) << (pos & 7);
}

/* Specialize both loops even when the compiler would share their body. */
static inline __attribute__((always_inline))
void unpack_codes(Ac3 *a, Group *groups, int i, int checked)
{
    static const int q7[] = {-6,-4,-2,0,2,4,6,6};
    static const int q15[] = {-14,-12,-10,-8,-6,-4,-2,0,2,4,6,8,10,12,14,14};
    Channel *c = &a->ch[i];
    int pos = a->bit;
    for (int j = c->start; j < c->end; j++) {
        int b = c->bap[j], v;
        if (!b) {
            if (!c->dither) continue;
            v = dither(a);
        } else if (b >= 6) {
            int bits = quantization_bits[b];
            uint32_t code = aligned_code(a, pos, bits, checked);
            pos += bits;
            v = (int32_t)code >> (32 - bits);
        } else if (b == 3 || b == 5) {
            int bits = quantization_bits[b];
            int code = aligned_code(a, pos, bits, checked) >> (32 - bits);
            pos += bits;
            v = b == 3 ? q7[code] : q15[code];
        } else {
            Group *g = groups + b;
            if (!g->left) {
                int bits = quantization_bits[b];
                int code = aligned_code(a, pos, bits, checked) >> (32 - bits);
                pos += bits;
                g->next = b == 1 ? a->q3[code] : b == 2 ? a->q5[code] : a->q11[code];
                g->left = b == 4 ? 2 : 3;
            }
            g->left--;
            v = *g->next++;
        }
        a->coeff[i][j] = v * a->step[b][c->exp[j]];
    }
    a->bit = pos;
}

static void unpack(Ac3 *a, Group *groups, int i)
{
    Channel *c = &a->ch[i];
    int count = c->end - c->start;
    if (!c->dither) memset(a->coeff[i] + c->start, 0, count * sizeof(float));
    /* At most 16 bits per bin, plus room for the final 32-bit load. */
    if (a->bits - a->bit >= count * 16 + 16)
        unpack_codes(a, groups, i, 0);
    else
        unpack_codes(a, groups, i, 1);
}

/* LFE comes last, but can consume a group started by another channel. */
static void skip_lfe(Ac3 *a, Group *groups)
{
    Channel *c = &a->ch[LFE];
    for (int j = c->start; j < c->end; j++) {
        int b = c->bap[j];
        if (b == 1 || b == 2 || b == 4) {
            if (groups[b].left) {
                groups[b].left--;
                continue;
            }
            groups[b].left = b == 4 ? 1 : 2;
        }
        a->bit += quantization_bits[b];
    }
}

static void expand(Ac3 *a, int i)
{
    Channel *c = &a->ch[i], *shared = &a->ch[CPL];
    for (int j = shared->start, sub = 0; j < shared->end; sub++) {
        int band = a->band[sub];
        float scale = c->coord[band];
        if (a->phase && i == 1 && a->invert[band]) scale = -scale;
        for (int k = 0; k < 12; k++, j++) {
            float v = a->coeff[CPL][j];
            if (!shared->bap[j] && c->dither) v = dither(a) * a->step[0][shared->exp[j]];
            a->coeff[i][j] = scale * v;
        }
    }
}

void ac3_mant(Ac3 *a)
{
    Group groups[5] = {0};
    int shared = 0;
    for (int i = 0; i < a->nch; i++) {
        unpack(a, groups, i);
        if (!shared && a->ch[i].coupled) {
            unpack(a, groups, CPL);
            shared = 1;
        }
    }
    if (a->h.lfeon) skip_lfe(a, groups);
    for (int i = 0; i < a->nch; i++)
        if (a->ch[i].coupled) expand(a, i);
    if (a->h.acmod == 2) {
        static const int edge[] = {13, 25, 37, 61, 253};
        int end = a->ch[0].end;
        if (end > a->ch[1].end) end = a->ch[1].end;
        for (int b = 0; b < 4; b++) {
            if (!a->remat[b]) continue;
            for (int j = edge[b]; j < edge[b+1] && j < end; j++) {
                float l = a->coeff[0][j], r = a->coeff[1][j];
                a->coeff[0][j] = l + r;
                a->coeff[1][j] = l - r;
            }
        }
    }
}
