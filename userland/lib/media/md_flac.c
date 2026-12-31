#include "media_int.h"
#include "dr_flac_os32.h"

typedef struct { drflac *dec; MPull io; } Flac;

static size_t rd(void *d, void *dst, size_t n)
{
    return mpull_read(&((Flac *)d)->io, dst, n);
}

static drflac_bool32 sk(void *d, int off, drflac_seek_origin origin)
{
    int whence = origin == DRFLAC_SEEK_SET ? 0 : origin == DRFLAC_SEEK_CUR ? 1 : 2;
    return !mpull_seek(&((Flac *)d)->io, off, whence);
}

static drflac_bool32 tl(void *d, drflac_int64 *pos)
{
    *pos = ((Flac *)d)->io.pos;
    return DRFLAC_TRUE;
}

static int flac_open(Media *m, MStream *s, void **d)
{
    Flac *st = calloc(1, sizeof(*st));
    if (!st) return OS32_ERR_NOSPC;
    st->io.f = &m->f;
    st->dec = drflac_open(rd, sk, tl, st, NULL);
    if (!st->dec) {
        free(st);
        return OS32_ERR_IO;
    }
    *d = st;
    s->hz = st->dec->sampleRate;
    s->ch = st->dec->channels;
    s->bits = st->dec->bitsPerSample;
    if (!s->ch || s->ch > 2 || !s->hz || s->hz > 192000) {
        s->why = MW_UNKNOWN;
        return OS32_ERR_NOSYS;
    }
    m->info.dur_ms = st->dec->totalPCMFrameCount * 1000 / s->hz;
    return 0;
}

static int audio(void *d, const u8 *p, u32 n, int eof, MPcmOut *o)
{
    Flac *st = d;
    s16 *dst = o->pcm + o->frames * o->ch;
    u32 want = (SHEET_FRAMES - o->frames) * o->skip;
    u32 room = (o->cap - o->frames) / o->skip * o->skip;
    u32 got = drflac_read_pcm_frames_s16(st->dec, want < room ? want : room, dst);
    o->le = 0;
    o->frames += aout_reduce(dst, got, o->ch, o->skip);
    return got != 0;
}

static int seek(void *d, s64 us, s64 *got)
{
    Flac *st = d;
    u32 hz = st->dec->sampleRate;
    u64 frame = us * hz / 1000000;
    if (!drflac_seek_to_pcm_frame(st->dec, frame)) return OS32_ERR_NOSYS;
    *got = frame * 1000000 / hz;
    return 0;
}

static void flac_close(void *d)
{
    if (d) drflac_close(((Flac *)d)->dec);
    free(d);
}

const MDecoder md_flac = { MC_FLAC, 0, flac_open, audio, .seek = seek, .close = flac_close };
