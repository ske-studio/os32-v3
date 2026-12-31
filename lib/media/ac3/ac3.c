/* oxideav-ac3 v0.0.15 (c0e5a95) の audblk.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"
#include <stdlib.h>

static void levels(float *q, int code, int base, int count)
{
    while (count) {
        q[--count] = (float)(2 * (code % base) - base + 1) / base;
        code /= base;
    }
}

Ac3 *ac3_new(void)
{
    Ac3 *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->seed = 1;
    for (int i = 0; i < 50; i++)
        memset(a->masktab + bndtab[i], i, bndsz[i]);
    for (int i = 0; i < 128; i++) {
        a->reverse[i] = (a->reverse[i >> 1] >> 1) | ((i & 1) << 6);
        if (i < 27) levels(a->q3[i], i, 3, 3);
        if (i < 125) levels(a->q5[i], i, 5, 3);
        if (i < 121) levels(a->q11[i], i, 11, 2);
    }
    for (int i = 0; i < 25; i++) a->half[i] = 1.0f / (1 << i);
    return a;
}

void ac3_free(Ac3 *a)
{
    free(a);
}

void ac3_reset(Ac3 *a)
{
    memset(a->delay, 0, sizeof(a->delay));
}

int ac3_frame(Ac3 *a, const uint8_t *p, uint32_t size, int16_t *pcm, int out_ch)
{
    if (!ac3_header(p, size, &a->h) || a->h.bsid > 8 || size != a->h.size ||
        (out_ch != 1 && out_ch != 2)) return -1;
    a->data = p;
    a->bits = size * 8;
    ac3_bsi(a);
    memset(a->ch, 0, sizeof(a->ch));
    memset(a->remat, 0, sizeof(a->remat));
    a->dyn[0] = a->dyn[1] = 1.0f;
    for (int b = 0; b < 6; b++) {
        if (ac3_block(a, b) < 0) return -1;
        ac3_mant(a);
        if (a->bit > a->bits) return -1;
        ac3_synth(a, pcm + b * 256 * out_ch, out_ch);
    }
    return 0;
}
