/* oxideav-ac3 v0.0.15 (c0e5a95) の audblk.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

static int larger(int x, int y)
{
    return x > y ? x : y;
}

static int lowcomp(int prev, int b, int next, int i)
{
    if (i >= 20) return larger(0, prev - 128);
    if (b + 256 == next) return i < 7 ? 384 : 320;
    return b > next ? larger(0, prev - 64) : prev;
}

void ac3_alloc(Ac3 *a, Channel *c)
{
    int psd[256], band[50];
    int first = a->masktab[c->start], last = a->masktab[c->end - 1];
    for (int j = c->start; j < c->end; j++)
        psd[j] = 3072 - 128 * c->exp[j];

    int j = c->start;
    for (int i = first; i <= last; i++) {
        int sum = psd[j++];
        while (j < c->end && j < bndtab[i] + bndsz[i]) {
            int v = psd[j++];
            int diff = (sum > v ? sum - v : v - sum) >> 1;
            sum = larger(sum, v) + latab[diff > 255 ? 255 : diff];
        }
        band[i] = sum;
    }

    int fast = 768 + 256 * a->fleak, slow = 768 + 256 * a->sleak;
    int snr = ((a->coarse - 15) * 16 + c->fine) * 4;
    int low = 0, initial = first == 0;
    j = c->start;
    for (int i = first; i <= last; i++) {
        int b = band[i], excite;
        if (!first && i < 22 && i < last)
            low = lowcomp(low, b, band[i+1], i);
        if (initial) {
            fast = b - c->gain;
            slow = b - a->sgain;
            excite = fast - low;
            if (i == 6 || (i >= 2 && b <= band[i+1])) initial = 0;
        } else {
            fast = larger(fast - a->fast, b - c->gain);
            slow = larger(slow - a->slow, b - a->sgain);
            excite = larger(fast - (i < 22 ? low : 0), slow);
        }
        if (b < a->knee) excite += (a->knee - b) >> 2;
        int mask = larger(excite, hth[a->h.fscod * 50 + i]) + c->delta[i];
        mask = (larger(0, mask - snr - a->floor) & 0x1fe0) + a->floor;
        while (j < c->end && j < bndtab[i] + bndsz[i]) {
            int addr = (psd[j] - mask) >> 5;
            c->bap[j++] = baptab[addr < 0 ? 0 : addr > 63 ? 63 : addr];
        }
    }
}
