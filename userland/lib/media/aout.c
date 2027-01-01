#include "media_int.h"

u32 aout_ahead(const MAout *a)
{
    u32 frames = 0;
    for (u32 i = a->r; i != a->w; i = (i + 1) % a->n)
        frames += a->sh[i].frames;
    return frames;
}

static void collect(MAout *a)
{
    unsigned long id, how;
    while (a->r != a->w && !sndl_voice_done(a->voice, &id, &how)) {
        MSheet *s = &a->sh[a->r];
        s->frames = 0;
        a->r = (a->r + 1) % a->n;
    }
}

void aout_reset(MAout *a, s64 got)
{
    sndl_voice_reset(a->voice);
    collect(a);
    a->sh[a->w].frames = 0;
    a->r = a->w = 0;
    a->last = got;
    a->started = a->done = 0;
}

void aout_close(MAout *a)
{
    aout_reset(a, 0);
    sndl_voice_delete(a->voice);
    free(a->sh[0].pcm);
    free(a->sh);
}

int aout_open(MAout *a, u32 hz, u32 ch, u32 cap)
{
    a->skip = (hz + 47999) / 48000;
    a->fmt = (SND2_Fmt){hz / a->skip, 16, ch, SND2_ENC_S16LE, 0};
    if (sndl_voice_new(&a->fmt, &a->voice)) return OS32_ERR_NOSPC;
    a->cap = cap;
    a->span = a->fmt.rate * MEDIA_AHEAD_MS / 1000;
    a->n = a->span / SHEET_FRAMES + 2;
    a->sh = calloc(a->n, sizeof(MSheet));
    if (!a->sh) {
        sndl_voice_delete(a->voice);
        return OS32_ERR_NOSPC;
    }
    s16 *pcm = malloc(a->n * cap * 2 * sizeof(s16));
    if (!pcm) {
        aout_close(a);
        return OS32_ERR_NOSPC;
    }
    for (u32 i = 0; i < a->n; i++) a->sh[i].pcm = pcm + i * cap * 2;
    return 0;
}

int aout_room(MAout *a, MPcmOut *o)
{
    collect(a);
    if (aout_ahead(a) >= a->span) return 0;
    MSheet *s = &a->sh[a->w];
    *o = (MPcmOut){s->pcm, a->cap, s->frames, a->fmt.rate, a->fmt.channels, a->skip, s->le};
    return 1;
}

u32 aout_reduce(s16 *pcm, u32 frames, u32 ch, u32 skip)
{
    if (skip == 1) return frames;
    u32 count = frames / skip;
    s16 *dst = pcm;
    for (u32 i = 0; i < count; i++) {
        int32_t left = 0, right = 0;
        for (u32 j = 0; j < skip; j++) {
            left += *pcm++;
            if (ch == 2) right += *pcm++;
        }
        *dst++ = left / (int)skip;
        if (ch == 2) *dst++ = right / (int)skip;
    }
    return count;
}

static int start(MAout *a)
{
    u32 ahead = aout_ahead(a);
    if (!a->paused && !a->hold && !a->started && ahead && (ahead >= a->span / 2 || a->done)) {
        if (sndl_voice_play(a->voice)) return OS32_ERR_IO;
        a->started = 1;
    }
    return 0;
}

int aout_release(MAout *a)
{
    a->hold = 0;
    return start(a);
}

int aout_push(MAout *a, const MPcmOut *o, s64 pts, int eof)
{
    a->done = eof;
    if (!o->frames) return start(a);
    MSheet *s = &a->sh[a->w];
    if (!s->frames) s->pts = pts;
    s->frames = o->frames;
    s->hz = o->hz;
    s->le = o->le;
    if (!eof && s->frames < SHEET_FRAMES) return 0;
    u32 samples = s->frames * o->ch;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    if (!o->le) aout_swap16(s->pcm, samples);
#endif
    if (sndl_voice_submit(a->voice, s->pcm, samples * 2, 0, &s->id)) return OS32_ERR_IO;
    a->w = (a->w + 1) % a->n;
    return start(a);
}

int aout_clock(MAout *a, s64 *us)
{
    u32 id, frame, gen;
    collect(a);
    if (!sndl_voice_pos(a->voice, &id, &frame, &gen)) {
        for (u32 i = a->r; i != a->w; i = (i + 1) % a->n) {
            MSheet *s = &a->sh[i];
            if (s->id == id)
                a->last = s->pts + (s64)frame * 1000000 / s->hz;
        }
    }
    *us = a->last;
    return a->done && a->r == a->w;
}

void aout_pause(MAout *a, int on)
{
    a->paused = !!on;
    if (on) {
        sndl_voice_stop(a->voice);
        a->started = 0;
    } else start(a);
}
