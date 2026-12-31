/* oxideav-ac3 v0.0.15 (c0e5a95) の imdct.rs・audblk.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

static Complex mul(Complex a, Complex b)
{
    return (Complex){a.re*b.re - a.im*b.im, a.re*b.im + a.im*b.re};
}

/* Pre-rotation into bit-reversed order, unscaled inverse FFT, post-rotation. */
static void transform(const float *x, int stride, Complex *z, const uint8_t *reverse)
{
    int n = 128 / stride;
    const Complex *tw = stride == 1 ? xcs512 : xcs256;
    for (int k = 0; k < n; k++) {
        Complex v = {x[(2*n-1-2*k)*stride], x[2*k*stride]};
        z[reverse[k] / stride] = mul(v, tw[k]);
    }
    for (int half = 1; half < n; half *= 2) {
        for (int i = 0; i < n; i += 2*half) {
            for (int k = 0; k < half; k++) {
                Complex u = z[i+k], v = mul(z[i+k+half], fftw[k*(64/half)]);
                z[i+k] = (Complex){u.re + v.re, u.im + v.im};
                z[i+k+half] = (Complex){u.re - v.re, u.im - v.im};
            }
        }
    }
    for (int k = 0; k < n; k++) z[k] = mul(z[k], tw[k]);
}

static void imdct(Ac3 *a, const float *x, int short_block, float *y)
{
    Complex z[128];
    if (short_block) {
        transform(x, 2, z, a->reverse);
        transform(x+1, 2, z+64, a->reverse);
    } else transform(x, 1, z, a->reverse);
    Complex *first = z + (short_block ? 0 : 64);
    Complex *second = z + (short_block ? 64 : 0);
    for (int k = 0; k < 64; k++) {
        y[2*k] = -first[k].im;
        y[2*k+1] = z[63-k].re;
        y[128+2*k] = -z[k].re;
        y[129+2*k] = first[63-k].im;
        y[256+2*k] = -z[64+k].re;
        y[257+2*k] = second[63-k].im;
        y[384+2*k] = second[k].im;
        y[385+2*k] = -z[127-k].re;
    }
}

void ac3_synth(Ac3 *a, int16_t *pcm, int out)
{
    static const float center[] = {0.7071f, 0.5946f, 0.5f, 0.5946f};
    static const float surround[] = {0.7071f, 0.5f, 0, 0.5f};
    int mode = a->h.acmod, has_center = (mode & 1) && mode != 1;
    float c = has_center ? center[a->center] : 0;
    float s = mode >= 4 ? surround[a->surround] : 0;
    if (mode == 4 || mode == 5) s *= 0.7071f;
    float scale = 65534.0f / (1.0f + c + s);
    memset(a->mix, 0, sizeof(a->mix));
    for (int side = 0; side < out; side++) {
        float row[5] = {0};
        row[mode == 1 ? 0 : side * (1 + has_center)] = 1;
        if (has_center) row[1] = c;
        if (mode >= 4) row[2 + has_center + (mode >= 6 ? side : 0)] = s;
        int used[2] = {0};
        for (int i = 0; i < a->nch; i++) {
            if (!row[i]) continue;
            int kind = a->ch[i].short_block;
            float gain = row[i] * scale * a->dyn[mode ? 0 : i];
            used[kind] = 1;
            for (int j = 0; j < 256; j++)
                a->mix[side][kind][j] += gain * a->coeff[i][j];
        }
        float *y = a->time[0];
        imdct(a, a->mix[side][!used[0]], !used[0], y);
        if (used[0] && used[1]) {
            imdct(a, a->mix[side][1], 1, a->time[1]);
            for (int j = 0; j < 512; j++) y[j] += a->time[1][j];
        }
        for (int j = 0; j < 256; j++) {
            float v = y[j] * window[j] + a->delay[side][j];
            a->delay[side][j] = y[256+j] * window[255-j];
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            pcm[j*out + side] = (int)(v + (v < 0 ? -0.5f : 0.5f));
        }
    }
}
