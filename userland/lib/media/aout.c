#include "media_int.h"

int aout_lent(const MAout *a)
{
    return a->sh[0].lent + a->sh[1].lent + a->sh[2].lent;
}

static void collect(MAout *a)
{
    unsigned long id, how;
    while (!sndl_voice_done(a->voice, &id, &how)) {
        for (int i = 0; i < 3; i++) {
            MSheet *s = &a->sh[i];
            if (s->lent && s->id == id) {
                s->lent = 0;
                s->frames = 0;
            }
        }
    }
}

void aout_reset(MAout *a, s64 got)
{
    sndl_voice_reset(a->voice);
    collect(a);
    for (int i = 0; i < 3; i++) a->sh[i].frames = 0;
    a->last = got;
    a->started = a->done = 0;
}

void aout_close(MAout *a)
{
    aout_reset(a, 0);
    sndl_voice_delete(a->voice);
    for (int i = 0; i < 3; i++) free(a->sh[i].pcm);
}

int aout_open(MAout *a, u32 hz, u32 ch)
{
    a->skip = (hz + 47999) / 48000;
    a->fmt = (SND2_Fmt){hz / a->skip, 16, ch, SND2_ENC_S16LE, 0};
    if (sndl_voice_new(&a->fmt, &a->voice)) return OS32_ERR_NOSPC;
    for (int i = 0; i < 3; i++) {
        a->sh[i].pcm = malloc(SHEET_CAP * 2 * sizeof(s16));
        if (!a->sh[i].pcm) {
            aout_close(a);
            return OS32_ERR_NOSPC;
        }
    }
    return 0;
}

int aout_room(MAout *a, MPcmOut *o)
{
    collect(a);
    if (aout_lent(a) == 3) return 0;
    MSheet *s = 0;
    for (int i = 0; i < 3; i++) {
        if (a->sh[i].lent) continue;
        s = &a->sh[i];
        if (s->frames) break;
    }
    *o = (MPcmOut){s->pcm, SHEET_CAP, s->frames, a->fmt.rate, a->fmt.channels, a->skip, s->le};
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
    int n = aout_lent(a);
    if (!a->paused && !a->hold && !a->started && n && (n >= 2 || a->done)) {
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
    MSheet *s = a->sh;
    while (s->pcm != o->pcm) s++;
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
    s->lent = 1;
    return start(a);
}

int aout_clock(MAout *a, s64 *us)
{
    u32 id, frame, gen;
    collect(a);
    if (!sndl_voice_pos(a->voice, &id, &frame, &gen)) {
        for (int i = 0; i < 3; i++) {
            MSheet *s = &a->sh[i];
            if (s->lent && s->id == id)
                a->last = s->pts + (s64)frame * 1000000 / s->hz;
        }
    }
    *us = a->last;
    return a->done && !aout_lent(a);
}

void aout_pause(MAout *a, int on)
{
    a->paused = !!on;
    if (on) {
        sndl_voice_stop(a->voice);
        a->started = 0;
    } else start(a);
}
