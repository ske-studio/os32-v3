#include "media_int.h"
#include "ivorbisfile.h"

typedef struct { OggVorbis_File vf; MPull io; u32 hz, ch; u8 end; } Vorbis;

static size_t rd(void *dst, size_t size, size_t count, void *d)
{
    return size ? mpull_read(&((Vorbis *)d)->io, dst, size * count) / size : 0;
}

static int sk(void *d, ogg_int64_t off, int whence)
{
    return mpull_seek(&((Vorbis *)d)->io, off, whence);
}

static long tl(void *d)
{
    return ((Vorbis *)d)->io.pos;
}

static int vorbis_open(Media *m, MStream *s, void **d)
{
    Vorbis *st = calloc(1, sizeof(*st));
    if (!st) return OS32_ERR_NOSPC;
    st->io.f = &m->f;
    ov_callbacks cb = { rd, sk, 0, tl };
    if (ov_open_callbacks(st, &st->vf, 0, 0, cb)) {
        free(st);
        return OS32_ERR_IO;
    }
    *d = st;
    vorbis_info *vi = ov_info(&st->vf, 0);
    s->hz = st->hz = vi->rate;
    s->ch = st->ch = vi->channels;
    s->bits = 16;
    if (!s->ch || s->ch > 2 || !s->hz || s->hz > 192000) {
        s->why = MW_UNKNOWN;
        return OS32_ERR_NOSYS;
    }
    m->info.dur_ms = ov_time_total(&st->vf, -1);
    return 0;
}

static int audio(void *d, const u8 *p, u32 bytes, int eof, MPcmOut *o)
{
    Vorbis *st = d;
    u32 n = 0, ch = st->ch, skip = o->skip;
    s16 *dst = o->pcm + o->frames * ch;
    u32 want = (SHEET_FRAMES - o->frames) * skip;
    u32 room = (o->cap - o->frames) / skip * skip;
    while (!st->end && (n < want || n % skip)) {
        u32 ask = n < want ? room - n : skip - n % skip;
        if (!ask) break;
        int link;
        long r = ov_read(&st->vf, (char *)(dst + n * ch), ask * 2 * ch, &link);
        if (r == OV_HOLE) continue;
        if (r < 0) return OS32_ERR_IO;
        if (!r) {
            st->end = 1;
            break;
        }
        /* 違う流れは一塊だけ飛ばして呼び手に戻す。 */
        vorbis_info *vi = ov_info(&st->vf, -1);
        if ((u32)vi->rate != st->hz || (u32)vi->channels != st->ch) break;
        n += r / (2 * ch);
    }
    o->le = 0;
    o->frames += aout_reduce(dst, n, ch, skip);
    return n || !st->end;
}

static int seek(void *d, s64 us, s64 *got)
{
    Vorbis *st = d;
    s64 ms = us / 1000;
    int rc = ms >= ov_time_total(&st->vf, -1) ?
        ov_pcm_seek(&st->vf, ov_pcm_total(&st->vf, -1)) : ov_time_seek(&st->vf, ms);
    if (rc) return OS32_ERR_NOSYS;
    st->end = 0;
    *got = ms * 1000;
    return 0;
}

static void vorbis_close(void *d)
{
    if (d) ov_clear(&((Vorbis *)d)->vf);
    free(d);
}

const MDecoder md_vorbis = { MC_VORBIS, 0, vorbis_open, audio, .seek = seek, .close = vorbis_close };
