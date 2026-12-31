#include "media_int.h"
#include "minimp3.h"
#include "ac3.h"

int mx_push(Media *m, int i, u64 off, u32 n, s64 pts, u32 flags)
{
    if (off > m->f.size || n > m->f.size - off) return 2;
    MQueue *q = &m->st[i].q;
    u8 *dst = mq_room(q, n);
    if (!dst) return 0;
    int rc = mio_copy(&m->f, off, dst, n);
    if (rc) return rc;
    mq_put(q, n, pts, flags);
    return 1;
}

int mx_audio_head(Media *m, MStream *s, const u8 *p, u32 n, u32 codec)
{
    if (codec == MC_AAC) {
        Adts h;
        if (adts_sync(p, n, &h) == n) return 0;
        return adts_config(m, s, h);
    }
    if (codec == MC_AC3) {
        static const u8 channels[] = {2,1,2,3,3,4,4,5};
        Ac3Hdr h;
        if (n < 8) return 0;
        if (!ac3_header(p, 8, &h) || h.bsid > 8) return 0;
        s->codec = MC_AC3;
        s->hz = h.hz;
        s->ch = channels[h.acmod] + h.lfeon;
        strcpy(m->info.a_name, "AC-3");
    } else {
        mp3dec_t dec;
        mp3dec_frame_info_t f;
        mp3dec_init(&dec);
        if (!mp3dec_decode_frame(&dec, p, n, NULL, &f)) return 0;
        s->pos += f.frame_offset;
        s->codec = MC_MPA;
        s->hz = f.hz;
        s->ch = f.channels;
        strcpy(m->info.a_name, "MP1");
        m->info.a_name[2] = '0' + f.layer;
    }
    return 1;
}

int mx_known(u32 codec)
{
    for (int i = 0; media_decoders[i]; i++)
        if (media_decoders[i]->codec == codec) return 1;
    return 0;
}

void mx_other(Media *m, int video, u32 codec, u32 why, const char *name)
{
    MediaInfo *info = &m->info;
    if (video && !info->v_codec) {
        info->v_codec = codec;
        info->v_why = why;
        strcpy(info->v_name, name);
    } else if (!video && !info->a_codec) {
        info->a_codec = codec;
        info->a_why = why;
        strcpy(info->a_name, name);
    }
}

void mx_audio_at(Media *m, s64 t)
{
    m->next_pts = t;
    m->samples = (t - m->st[m->ai].start) * m->ao.fmt.rate / 1000000;
}

/* Queued bytes have been read but not played. */
s64 mx_played(Media *m, s64 pos)
{
    for (u32 i = 0; i < m->nst; i++) pos -= m->st[i].q.w - m->st[i].q.r;
    return pos;
}

/* Bytes per second played so far, or 0 before two seconds. */
s64 mx_rate(Media *m, s64 pos)
{
    return m->now < 2000000 ? 0 : pos * 1000000 / m->now;
}
