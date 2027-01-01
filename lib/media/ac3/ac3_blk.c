/* oxideav-ac3 v0.0.15 (c0e5a95) の audblk.rs・drc.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

static int coupling(Ac3 *a, int block)
{
    Channel *c = &a->ch[CPL];
    if (take(a, 1)) {
        a->coupling = take(a, 1);
        for (int i = 0; i < a->nch; i++)
            a->ch[i].coupled = a->coupling && take(a, 1);
        if (a->coupling) {
            a->phase = a->h.acmod == 2 && take(a, 1);
            int first = take(a, 4);
            int end = take(a, 4) + 3;
            if (first >= end) return -1;
            c->start = 37 + 12 * first;
            c->end = 37 + 12 * end;
            a->bands = 1;
            for (int i = 1; i < end - first; i++) {
                if (!take(a, 1)) a->bands++;
                a->band[i] = a->bands - 1;
            }
        }
    } else if (!block) return -1;

    if (!a->coupling) return 0;
    int any = 0;
    for (int i = 0; i < a->nch; i++) {
        Channel *ch = &a->ch[i];
        if (!ch->coupled) continue;
        if (take(a, 1)) {
            any = ch->valid = 1;
            int master = 3 * take(a, 2);
            for (int j = 0; j < a->bands; j++) {
                int e = take(a, 4);
                int m = take(a, 4);
                ch->coord[j] = (e == 15 ? m * 0.5f : (16 + m) * 0.25f) /
                               (1 << (e + master));
            }
        } else if (!ch->valid) return -1;
    }
    if (a->phase && any)
        for (int i = 0; i < a->bands; i++) a->invert[i] = take(a, 1);
    return 0;
}

static void exponents(Ac3 *a, Channel *c)
{
    int repeat = 1 << (c->strategy - 1);
    int pos = c->start, e = take(a, 4);
    if (pos) e *= 2;
    else c->exp[pos++] = e;
    while (pos < c->end) {
        int code = take(a, 7);
        int step[] = {code / 25, code / 5 % 5, code % 5};
        for (int j = 0; j < 3; j++) {
            e += step[j] - 2;
            int count = c->end - pos;
            if (count > repeat) count = repeat;
            uint32_t value = e < 0 ? 0 : e > 24 ? 24 : e;
            if (count == 4) {
                uint32_t four = value * 0x01010101u;
                __builtin_memcpy(c->exp + pos, &four, sizeof(four));
            } else {
                if (count >= 2) {
                    uint16_t two = value * 0x0101u;
                    __builtin_memcpy(c->exp + pos, &two, sizeof(two));
                }
                if (count & 1) c->exp[pos + count - 1] = value;
            }
            pos += count;
        }
    }
    if (c < &a->ch[CPL]) a->bit += 2;
}

static void deltas(Ac3 *a, Channel **order, int n)
{
    int mode[6];
    for (int i = 0; i < n; i++) mode[i] = take(a, 2);
    for (int i = 0; i < n; i++) {
        Channel *c = order[i];
        if (!mode[i]) continue;
        memset(c->delta, 0, sizeof(c->delta));
        if (mode[i] != 1) continue;
        int segments = take(a, 3) + 1, band = 0;
        while (segments--) {
            band += take(a, 5);
            int len = take(a, 4);
            int v = take(a, 3);
            while (len-- && band < 50)
                c->delta[band++] = (v >= 4 ? v - 3 : v - 4) * 128;
        }
    }
}

int ac3_block(Ac3 *a, int block)
{
    for (int i = 0; i < a->nch; i++) a->ch[i].short_block = take(a, 1);
    for (int i = 0; i < a->nch; i++) a->ch[i].dither = take(a, 1);
    for (int i = 0; i < (a->h.acmod ? 1 : 2); i++) {
        if (take(a, 1)) {
            int d = take(a, 8);
            a->dyn[i] = (32 + (d & 31)) * (1 << ((d >> 5) ^ 4)) / 512.0f;
        }
    }
    if (coupling(a, block) < 0) return -1;
    Channel *cpl = &a->ch[CPL];
    if (a->h.acmod == 2 && take(a, 1)) {
        int n = !a->coupling || cpl->start > 61 ? 4 : cpl->start > 37 ? 3 : 2;
        for (int i = 0; i < 4; i++) a->remat[i] = i < n && take(a, 1);
    }

    /* Side information is ordered coupling, full-band channels, LFE. */
    Channel *order[7];
    int n = 0;
    if (a->coupling) order[n++] = cpl;
    for (int i = 0; i < a->nch; i++) order[n++] = &a->ch[i];
    if (a->h.lfeon) {
        a->ch[LFE].end = 7;
        order[n++] = &a->ch[LFE];
    }
    for (int i = 0; i < n; i++) {
        Channel *c = order[i];
        c->strategy = take(a, c == &a->ch[LFE] ? 1 : 2);
        if (!block && !c->strategy) return -1;
    }
    for (int i = 0; i < a->nch; i++) {
        Channel *c = &a->ch[i];
        if (!c->strategy) continue;
        if (c->coupled) c->end = cpl->start;
        else {
            int bw = take(a, 6);
            if (bw > 60) return -1;
            c->end = 73 + 3 * bw;
        }
    }
    for (int i = 0; i < n; i++)
        if (order[i]->strategy) exponents(a, order[i]);

    int baie = take(a, 1);
    if (baie) {
        a->slow = slowdec[take(a, 2)];
        a->fast = fastdec[take(a, 2)];
        a->sgain = slowgain[take(a, 2)];
        a->knee = dbpbtab[take(a, 2)];
        a->floor = floortab[take(a, 3)];
    }
    int snr = take(a, 1);
    if (snr) {
        a->coarse = take(a, 6);
        for (int i = 0; i < n; i++) {
            order[i]->fine = take(a, 4);
            order[i]->gain = fastgain[take(a, 3)];
        }
    }
    int leak = a->coupling && take(a, 1);
    if (leak) {
        a->fleak = take(a, 3);
        a->sleak = take(a, 3);
    }
    int dba = take(a, 1);
    if (dba) deltas(a, order, n - a->h.lfeon);
    if (take(a, 1)) {
        int bytes = take(a, 9);
        a->bit += bytes * 8;
    }
    int offsets = a->coarse;
    for (int i = 0; i < n; i++) offsets |= order[i]->fine;
    for (int i = 0; i < n; i++) {
        Channel *c = order[i];
        if (!offsets) memset(c->bap, 0, sizeof(c->bap));
        else if (c->strategy || baie || snr || dba || (c == cpl && leak))
            ac3_alloc(a, c);
    }
    return 0;
}
