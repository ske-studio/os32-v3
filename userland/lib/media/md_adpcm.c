#include "media_int.h"
#include "../../../sys/include/endian_le.h"

#define ADPCM_BLOCK_MAX 8192u

typedef struct {
    u32 stride, spb;
    const u8 *coef;
    u32 count;
} Adpcm;

static int adpcm_open(Media *m, MStream *s, void **d)
{
    Wav *w = m->rs;
    int ima = le16_rd(s->extra) == 17;
    u32 count = !ima && s->extra_len >= 22 ? le16_rd(s->extra + 20) : 0;
    if (s->ch < 1 || s->ch > 2 || s->bits != 4 || !s->hz || s->hz > 192000 ||
        !w->spb || w->spb * ((s->hz + 47999) / 48000) > ADPCM_BLOCK_MAX ||
        (ima ? w->stride % (4 * s->ch) != 0 : count < 7 || s->extra_len < 22 + 4 * count)) {
        s->why = MW_UNKNOWN;
        return OS32_ERR_NOSYS;
    }
    Adpcm *a = malloc(sizeof(*a));
    if (!a) return OS32_ERR_NOSPC;
    *a = (Adpcm){w->stride, w->spb, ima ? NULL : s->extra + 22, count};
    *d = a;
    return 0;
}

static int clamp16(int x)
{
    return x < -32768 ? -32768 : x > 32767 ? 32767 : x;
}

static void ima_block(const u8 *p, s16 *dst, u32 ch, u32 frames)
{
    static const int change[] = {-1,-1,-1,-1,2,4,6,8};
    static const s16 steps[] = {
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,
        73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,
        449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,
        2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,
        7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,
        24623,27086,29794,32767
    };
    for (u32 c = 0; c < ch; c++, p += 4) {
        int value = (s16)le16_rd(p), index = p[2] > 88 ? 88 : p[2];
        dst[c] = value;
        for (u32 i = 1; i < frames; i += 8) {
            u32 word = le32_rd(p + (1 + i / 8) * 4 * ch);
            for (u32 j = 0; j < 8; j++, word >>= 4) {
                int step = steps[index], code = word & 7;
                int diff = step >> 3;
                if (code & 1) diff += step >> 2;
                if (code & 2) diff += step >> 1;
                if (code & 4) diff += step;
                value = clamp16(value + ((word & 8) ? -diff : diff));
                dst[(i + j) * ch + c] = value;
                index += change[code];
                if (index < 0) index = 0;
                if (index > 88) index = 88;
            }
        }
    }
}

static void ms_block(const Adpcm *a, const u8 *p, s16 *dst, u32 ch)
{
    static const int scale[] = {230,230,230,230,307,409,512,614,768,614,512,409,307,230,230,230};
    int delta[2], k1[2], k2[2];
    for (u32 c = 0; c < ch; c++) {
        const u8 *pair = a->coef + 4 * (p[c] < a->count ? p[c] : 0);
        k1[c] = (s16)le16_rd(pair);
        k2[c] = (s16)le16_rd(pair + 2);
        delta[c] = (s16)le16_rd(p + ch + 2 * c);
        dst[ch + c] = (s16)le16_rd(p + 3 * ch + 2 * c);
        dst[c] = (s16)le16_rd(p + 5 * ch + 2 * c);
    }
    u32 out = 2 * ch;
    for (u32 i = 7 * ch; i < a->stride; i++) {
        for (u32 j = 0; j < 2; j++, out++) {
            u32 c = j & (ch - 1);
            int code = j ? p[i] & 15 : p[i] >> 4;
            int pred = (dst[out - ch] * k1[c] + dst[out - 2 * ch] * k2[c]) / 256;
            dst[out] = clamp16(pred + (code < 8 ? code : code - 16) * delta[c]);
            delta[c] = delta[c] * scale[code] / 256;
            if (delta[c] < 16) delta[c] = 16;
        }
    }
}

static int audio(void *d, const u8 *p, u32 n, int eof, MPcmOut *o)
{
    Adpcm *a = d;
    u32 blocks = n / a->stride, room = (o->cap - o->frames) / a->spb;
    /* 平均後に 1,024 に届く最初の組まで。末尾以外は skip 塊で 1 組。 */
    u32 need = (SHEET_FRAMES - o->frames + a->spb - 1) / a->spb * o->skip;
    if (blocks > need) blocks = need;
    if (blocks > room) blocks = room;
    if (!eof || blocks < n / a->stride) blocks -= blocks % o->skip;
    s16 *pcm = o->pcm + o->frames * o->ch;
    for (u32 i = 0; i < blocks; i++, p += a->stride) {
        s16 *dst = pcm + i * a->spb * o->ch;
        if (a->coef) ms_block(a, p, dst, o->ch);
        else ima_block(p, dst, o->ch, a->spb);
    }
    o->le = 0;
    o->frames += aout_reduce(pcm, blocks * a->spb, o->ch, o->skip);
    return blocks * a->stride;
}

const MDecoder md_adpcm = {.codec = MC_ADPCM, .open = adpcm_open, .audio = audio, .close = free};
