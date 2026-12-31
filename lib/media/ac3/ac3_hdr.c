/* oxideav-ac3 v0.0.15 (c0e5a95) の syncinfo.rs・bsi.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

int ac3_header(const uint8_t *p, uint32_t n, Ac3Hdr *h)
{
    static const int rates[] = {48000, 44100, 32000, 0};
    if (n < 8 || p[0] != 11 || p[1] != 119) return 0;
    h->bsid = p[5] >> 3;
    h->fscod = p[4] >> 6;
    h->hz = rates[h->fscod];
    if (h->bsid > 16) return 0;
    if (h->bsid > 10) {
        h->kind = 2;
        h->size = (((p[2] & 7) << 8) | p[3]) * 2 + 2;
        h->acmod = (p[4] >> 1) & 7;
        h->lfeon = p[4] & 1;
        h->kbps = 0;
        return 1;
    }
    int code = p[4] & 63;
    if (!h->hz || code >= 38) return 0;
    h->kind = 1;
    h->kbps = kbps[code >> 1];
    h->size = h->fscod == 1 ? (h->kbps * 320 / 147 + (code & 1)) * 2 :
              h->kbps * (h->fscod ? 6 : 4);
    int mode = h->acmod = p[6] >> 5;
    int bit = 3 + 2 * ((mode & 1) && mode != 1) + 2 * !!(mode & 4) + 2 * (mode == 2);
    h->lfeon = (p[6] >> (7 - bit)) & 1;
    return 1;
}

void ac3_bsi(Ac3 *a)
{
    static const int channels[] = {2,1,2,3,3,4,4,5};
    int mode = a->h.acmod;
    a->nch = channels[mode];
    a->bit = 51;
    if ((mode & 1) && mode != 1) a->center = take(a, 2);
    if (mode & 4) a->surround = take(a, 2);
    a->bit += 1 + 2 * (mode == 2);
    for (int i = 0; i < (mode ? 1 : 2); i++) {
        a->bit += 5;
        if (take(a, 1)) a->bit += 8;
        if (take(a, 1)) a->bit += 8;
        if (take(a, 1)) a->bit += 7;
    }
    a->bit += 2;
    if (take(a, 1)) a->bit += 14;
    if (take(a, 1)) a->bit += 14;
    if (take(a, 1)) {
        int bytes = take(a, 6) + 1;
        a->bit += 8 * bytes;
    }
}
