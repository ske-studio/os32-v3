/* oxideav-ac3 v0.0.15 (c0e5a95) の audblk.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

typedef struct {
    const float *next;
    int left;
} Group;

static float dither(Ac3 *a)
{
    uint32_t x = a->seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    a->seed = x;
    return ((int)((x * 0x9e3779b1u) >> 16) - 32768) * (0.707f / 32768);
}

static float mantissa(Ac3 *a, Group *groups, int b)
{
    int bits = quantization_bits[b];
    if (b == 1 || b == 2 || b == 4) {
        Group *g = groups + b;
        if (!g->left) {
            int code = take(a, bits);
            g->next = b == 1 ? a->q3[code] : b == 2 ? a->q5[code] : a->q11[code];
            g->left = b == 4 ? 2 : 3;
        }
        g->left--;
        return *g->next++;
    }
    int code = take(a, bits);
    if (b == 3 || b == 5) {
        int levels = (1 << bits) - 1;
        if (code == levels) code--;
        return (float)(2 * code - levels + 1) / levels;
    }
    int sign = 1 << (bits - 1);
    return ((code ^ sign) - sign) * a->half[bits - 1];
}

static void unpack(Ac3 *a, Group *groups, int i)
{
    Channel *c = &a->ch[i];
    for (int j = c->start; j < c->end; j++) {
        float v = c->bap[j] ? mantissa(a, groups, c->bap[j]) :
                  c->dither ? dither(a) : 0.0f;
        if (i != LFE) a->coeff[i][j] = v * a->half[c->exp[j]];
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
            if (!shared->bap[j] && c->dither) v = dither(a) / (1 << shared->exp[j]);
            a->coeff[i][j] = scale * v;
        }
    }
}

void ac3_mant(Ac3 *a)
{
    Group groups[5] = {0};
    int shared = 0;
    memset(a->coeff, 0, sizeof(a->coeff));
    for (int i = 0; i < a->nch; i++) {
        unpack(a, groups, i);
        if (!shared && a->ch[i].coupled) {
            unpack(a, groups, CPL);
            shared = 1;
        }
    }
    if (a->h.lfeon) unpack(a, groups, LFE);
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
