#ifndef AC3_INT_H
#define AC3_INT_H
#include "ac3.h"
#include "../../../sys/include/endian_be.h"
#include <string.h>

enum { CPL = 5, LFE = 6 };
typedef struct { float re, im; } Complex;
typedef struct {
    int start, end, strategy, gain, fine;
    int coupled, valid, short_block, dither;
    float coord[18];
    uint8_t exp[256], bap[256];
    int delta[50];
} Channel;

struct Ac3 {
    const uint8_t *data;
    int bit, bits;
    Ac3Hdr h;
    int nch, center, surround;
    Channel ch[7];
    int coupling, phase, bands, band[18], invert[18], remat[4];
    int slow, fast, sgain, knee, floor, coarse, fleak, sleak;
    float dyn[2], coeff[6][256], mix[2][2][256], delay[2][256];
    uint32_t seed;
    uint8_t masktab[256], reverse[128];
    int q3[32][3], q5[128][3], q11[128][2];
    float step[16][32];    /* quantizer step scaled by 2^-exp */
};

/* Up to 16 bits. A truncated block is rejected after parsing. */
static inline int read_bits(const Ac3 *a, int pos, int n)
{
    if (pos + n > a->bits) return 0;
    const uint8_t *p = a->data + (pos >> 3);
    int left = (a->bits >> 3) - (pos >> 3);
    uint32_t v;
    if (left >= 4) v = be32(p);
    else {
        v = (uint32_t)p[0] << 24;
        if (left >= 2) v |= p[1] << 16;
        if (left == 3) v |= p[2] << 8;
    }
    return (v << (pos & 7)) >> (32 - n);
}

static inline int take(Ac3 *a, int n)
{
    int pos = a->bit;
    a->bit += n;
    return read_bits(a, pos, n);
}

void ac3_bsi(Ac3 *a);
int ac3_block(Ac3 *a, int block);
void ac3_alloc(Ac3 *a, Channel *c);
void ac3_mant(Ac3 *a);
void ac3_synth(Ac3 *a, int16_t *pcm, int out);
extern const uint16_t kbps[19];
extern const int16_t slowdec[4];
extern const int16_t fastdec[4];
extern const int16_t slowgain[4];
extern const int16_t dbpbtab[4];
extern const int16_t floortab[8];
extern const int16_t fastgain[8];
extern const uint8_t bndtab[50];
extern const uint8_t bndsz[50];
extern const uint8_t latab[260];
extern const int16_t hth[150];
extern const uint8_t baptab[64];
extern const uint8_t quantization_bits[16];
extern const float window[256];
extern const Complex xcs512[128];
extern const Complex xcs256[64];
extern const Complex fftw[96];
#endif
