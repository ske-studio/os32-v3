/* oxideav-ac3 v0.0.15 (c0e5a95) の imdct.rs・audblk.rs を C に書き直した。
 * Copyright (c) 2026 Karpelès Lab Inc.、MIT */
#include "ac3_int.h"

static Complex mul(Complex a, Complex b)
{
    return (Complex){a.re*b.re - a.im*b.im, a.re*b.im + a.im*b.re};
}

/* Binary reversal puts the four inputs in order 0, 2, 1, 3. */
static inline void butterfly(Complex *z, int h, int t)
{
    Complex a = z[0], b = z[h], c = z[2*h], d = z[3*h];
    if (t) {
        b = mul(b, fftw[2*t]);
        c = mul(c, fftw[t]);
        d = mul(d, fftw[3*t]);
    }
    Complex even = {a.re + b.re, a.im + b.im};
    Complex odd = {c.re + d.re, c.im + d.im};
    Complex diff = {a.re - b.re, a.im - b.im};
    Complex rot = {d.im - c.im, c.re - d.re};
    z[0] = (Complex){even.re + odd.re, even.im + odd.im};
    z[h] = (Complex){diff.re + rot.re, diff.im + rot.im};
    z[2*h] = (Complex){even.re - odd.re, even.im - odd.im};
    z[3*h] = (Complex){diff.re - rot.re, diff.im - rot.im};
}

/* Pre-rotation into bit-reversed order, unscaled inverse FFT, post-rotation. */
static void transform(const float *x, int stride, Complex *z, const uint8_t *reverse)
{
    int n = 128 / stride;
    const Complex *tw = stride == 1 ? xcs512 : xcs256;
    for (int k = 0; k < n; k++) {
        Complex v = {x[(2*n-1-2*k)*stride], x[2*k*stride]};
        z[reverse[k] >> (stride - 1)] = mul(v, tw[k]);
    }
    for (int h = 1; h <= 16; h *= 4) {
        int step = 32 / h;
        for (int i = 0; i < n; i += 4*h) {
            butterfly(z+i, h, 0);
            for (int k = 1; k < h; k++) butterfly(z+i+k, h, k*step);
        }
    }
    if (n == 128) {
        for (int k = 0; k < 64; k++) {
            Complex u = z[k], v = z[k+64];
            if (k) v = mul(v, fftw[k]);
            z[k] = (Complex){u.re + v.re, u.im + v.im};
            z[k+64] = (Complex){u.re - v.re, u.im - v.im};
        }
    }
    for (int k = 0; k < n; k++) z[k] = mul(z[k], tw[k]);
}

static inline int16_t sample16(float v)
{
    /* At 1.5 * 2^52 the binary64 spacing is one sample. */
    double biased = 0x1.8p52 + v;
    uint64_t bits;
    __builtin_memcpy(&bits, &biased, sizeof(bits));
    int32_t sample = (int32_t)bits;
    if (sample > 32767) sample = 32767;
    if (sample < -32768) sample = -32768;
    return sample;
}

static void output(Ac3 *a, int side, int16_t *pcm, int out, int *used)
{
    Complex z[128];
    if (used[0]) transform(a->mix[side][0], 1, z, a->reverse);
    if (used[1]) {
        Complex pair[128];
        Complex *short_z = used[0] ? pair : z;
        const float *x = a->mix[side][1];
        transform(x, 2, short_z, a->reverse);
        transform(x+1, 2, short_z+64, a->reverse);
        if (used[0]) {
            /* Short transforms exchange the two imaginary halves. */
            for (int k = 0; k < 64; k++) {
                z[k].re += pair[k].re;
                z[k].im += pair[64+k].im;
                z[64+k].re += pair[64+k].re;
                z[64+k].im += pair[k].im;
            }
        }
    }
    const Complex *first = z + (used[0] ? 64 : 0);
    const Complex *second = z + (used[0] ? 0 : 64);
    float *delay = a->delay[side];
    for (int k = 0; k < 64; k++) {
        int j = 2*k;
        pcm[j*out] = sample16(-first[k].im * window[j] + delay[j]);
        pcm[(j+1)*out] = sample16(z[63-k].re * window[j+1] + delay[j+1]);
        pcm[(128+j)*out] = sample16(-z[k].re * window[128+j] + delay[128+j]);
        pcm[(129+j)*out] = sample16(first[63-k].im * window[129+j] + delay[129+j]);
        delay[j] = -z[64+k].re * window[255-j];
        delay[j+1] = second[63-k].im * window[254-j];
        delay[128+j] = second[k].im * window[127-j];
        delay[129+j] = -z[127-k].re * window[126-j];
    }
}

static float *mix_plane(Ac3 *a, int side, int kind, int used[2][2])
{
    float *dst = a->mix[side][kind];
    if (!used[side][kind]) {
        memset(dst, 0, sizeof(a->mix[side][kind]));
        used[side][kind] = 1;
    }
    return dst;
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
    int used[2][2] = {0};
    for (int i = 0; i < a->nch; i++) {
        int middle = has_center && i == 1;
        int rear = i >= 2 + has_center;
        int both = mode == 1 || middle || (rear && mode < 6);
        int side = !both && (rear ? i == 3 + has_center : i != 0);
        float weight = middle ? c : rear ? s : 1.0f;
        if (side >= out || !weight) continue;
        float gain = weight * scale * a->dyn[mode ? 0 : i];
        Channel *ch = &a->ch[i];
        int end = ch->coupled ? a->ch[CPL].end : ch->end;
        int kind = ch->short_block;
        float *dst = mix_plane(a, side, kind, used);
        if (both && out == 2) {
            float *right = mix_plane(a, 1, kind, used);
            for (int j = 0; j < end; j++) {
                float v = gain * a->coeff[i][j];
                dst[j] += v;
                right[j] += v;
            }
        } else {
            for (int j = 0; j < end; j++) dst[j] += gain * a->coeff[i][j];
        }
    }
    for (int side = 0; side < out; side++)
        output(a, side, pcm + side, out, used[side]);
}
