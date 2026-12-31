#include "media_int.h"
#include "../../../sys/include/endian_le.h"

static int pcm_open(Media *m, MStream *s, void **d)
{
    if (!s->hz || s->hz > 192000 || (s->ch != 1 && s->ch != 2) ||
        (s->bits != 8 && s->bits != 16 && s->bits != 24 && !(s->be && s->bits == 20))) {
        s->why = MW_UNKNOWN;
        return OS32_ERR_NOSYS;
    }
    *d = s;
    return 0;
}

static __attribute__((noinline)) void md_pcm_convert(s16 *dst, const u8 *p, u32 count, u32 bits)
{
    u32 step = bits / 8;
#if defined(__i386__) || defined(__x86_64__)
    /* media_open checked MMX. Expand unsigned bytes or gather the high words. */
    if (bits == 8) {
        const u64 bias = 0x8080808080808080ULL;
        for (; count >= 8; count -= 8, p += 8, dst += 8)
            __asm__ volatile("movq (%0), %%mm0; pxor %2, %%mm0;"
                             "pxor %%mm1, %%mm1; pxor %%mm2, %%mm2;"
                             "punpcklbw %%mm0, %%mm1; punpckhbw %%mm0, %%mm2;"
                             "movq %%mm1, (%1); movq %%mm2, 8(%1)"
                             :: "r"(p), "r"(dst), "m"(bias) : "memory");
    } else {
        for (; count >= 4; count -= 4, p += 12, dst += 4)
            __asm__ volatile("movd 1(%0), %%mm0; movd 4(%0), %%mm1;"
                             "movd 7(%0), %%mm2; movd 8(%0), %%mm3; psrld $16, %%mm3;"
                             "punpcklwd %%mm1, %%mm0; punpcklwd %%mm3, %%mm2;"
                             "punpckldq %%mm2, %%mm0; movq %%mm0, (%1)"
                             :: "r"(p), "r"(dst) : "memory");
    }
    __asm__ volatile("emms" ::: "memory");
#endif
    for (; count >= 2; count -= 2, p += step * 2, dst += 2) {
        if (bits == 8) {
            dst[0] = (p[0] ^ 128) << 8;
            dst[1] = (p[1] ^ 128) << 8;
        } else {
            dst[0] = le16_rd(p + 1);
            dst[1] = le16_rd(p + 4);
        }
    }
    if (count) *dst = bits == 8 ? (p[0] ^ 128) << 8 : le16_rd(p + 1);
}

/* DVD LPCM stores the low bits after each pair of frames. */
static void lpcm(s16 *dst, const u8 *p, u32 frames, u32 ch, u32 bits)
{
    u32 step = bits == 16 ? 4 : bits * ch / 4;
    u32 words = bits == 16 ? 1 : ch;
    u32 samples = frames * ch;
    for (; samples >= words * 2; samples -= words * 2, p += step) {
        for (u32 i = 0; i < words; i++, dst += 2) {
            u32 v;
            __builtin_memcpy(&v, p + 4*i, 4);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            v = ((v & 0xff00ff) << 8) | ((v >> 8) & 0xff00ff);
#endif
            __builtin_memcpy(dst, &v, 4);
        }
    }
    if (samples) *dst = (p[0] << 8) | p[1];
}

static int audio(void *d, const u8 *p, u32 n, int eof, MPcmOut *o)
{
    MStream *s = d;
    u32 group = s->be && s->bits > 16 ? 2 : 1;
    u32 stride = group * s->ch * s->bits / 8;
    u32 frames = n / stride * group;
    u32 room = o->cap - o->frames;
    if (frames > room) frames = room;
    frames -= frames % (group > o->skip ? group : o->skip);
    if (!frames) return eof ? n : 0;
    s16 *dst = o->pcm + o->frames * s->ch;
    o->le = !s->be && s->bits == 16;
    if (s->be) lpcm(dst, p, frames, s->ch, s->bits);
    else if (o->le) {
        memcpy(dst, p, frames * stride);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        if (o->skip > 1) {
            aout_swap16(dst, frames * s->ch);
            o->le = 0;
        }
#endif
    } else md_pcm_convert(dst, p, frames * s->ch, s->bits);
    o->frames += aout_reduce(dst, frames, s->ch, o->skip);
    return frames / group * stride;
}

const MDecoder md_pcm = {.codec = MC_PCM, .open = pcm_open, .audio = audio};
