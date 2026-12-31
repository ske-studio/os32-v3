#include "media_int.h"
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

static int mpa_open(Media *m, MStream *s, void **d)
{
    *d = calloc(1, sizeof(mp3dec_t));
    if (!*d) return OS32_ERR_NOSPC;
    mp3dec_init(*d);
    return 0;
}

static int audio(void *d, const u8 *p, u32 n, int eof, MPcmOut *o)
{
    u32 used = 0;
    o->le = 0;
    while (o->frames < SHEET_FRAMES && used < n && (eof || n - used >= 16384)) {
        mp3dec_frame_info_t f;
        int samples = mp3dec_decode_frame(d, p + used, n - used,
                                          o->pcm + o->frames * o->ch, &f);
        used += f.frame_bytes;
        if (samples && f.hz == o->hz && f.channels == o->ch) o->frames += samples;
    }
    return used;
}

static void flush(void *d)
{
    mp3dec_init(d);
}

const MDecoder md_mpa = {.codec = MC_MPA, .open = mpa_open, .audio = audio, .flush = flush, .close = free};
