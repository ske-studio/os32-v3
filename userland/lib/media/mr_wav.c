#include "media_int.h"
#include "../../../sys/include/endian_le.h"

typedef struct { u64 start, end; } Wav;

static int probe(const u8 *p, u32 n, const char *ext)
{
    return n >= 12 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WAVE", 4) ? 100 : 0;
}

static int wav_open(Media *m)
{
    static const u8 pcm_guid[] = {1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
    MStream *s = m->st;
    for (u64 off = 12; off + 8 <= m->f.size;) {
        const u8 *p = mio_at(&m->f, off, 8);
        if (!p) return OS32_ERR_IO;
        u64 n = le32_rd(p + 4);
        off += 8;
        if (!memcmp(p, "fmt ", 4)) {
            if (n < 16 || !(p = mio_at(&m->f, off, n >= 40 ? 40 : 16))) return OS32_ERR_IO;
            u16 tag = le16_rd(p);
            int pcm = tag == 1 || (tag == 0xfffe && n >= 40 && le16_rd(p + 16) >= 22 &&
                                   !memcmp(p + 24, pcm_guid, sizeof(pcm_guid)));
            s->codec = pcm ? MC_PCM : MC_OTHER;
            s->ch = le16_rd(p + 2);
            s->hz = le32_rd(p + 4);
            s->bits = le16_rd(p + 14);
            strcpy(m->info.a_name, pcm ? "PCM" : tag == 3 ? "Float" : "WAV");
        } else if (!memcmp(p, "data", 4)) {
            if (!s->codec) return OS32_ERR_IO;
            if (n == 0xffffffffu || n > m->f.size - off) n = m->f.size - off;
            u32 stride = s->ch * (s->bits / 8);
            if (stride && s->hz) {
                n -= n % stride;
                m->info.dur_ms = n / stride * 1000 / s->hz;
                m->info.bitrate = stride * 8 * s->hz;
            }
            Wav *w = malloc(sizeof(*w));
            if (!w) return OS32_ERR_NOSPC;
            *w = (Wav){off, off + n};
            m->rs = w;
            m->nst = 1;
            s->pos = off;
            return 0;
        }
        off += n + (n & 1);
    }
    return OS32_ERR_IO;
}

static int fill(Media *m, int want)
{
    Wav *w = m->rs;
    MStream *s = &m->st[want];
    u64 left = w->end - s->pos;
    if (!left) return 2;
    u32 n = left < sizeof(m->f.buf) ? left : sizeof(m->f.buf);
    u8 *dst = mq_room(&s->q, n);
    if (!dst) {
        m->full = want;
        return 0;
    }
    if (mio_copy(&m->f, s->pos, dst, n)) return OS32_ERR_IO;
    u32 stride = s->ch * (s->bits / 8);
    mq_put(&s->q, n, (s->pos - w->start) / stride * 1000000 / s->hz, 0);
    s->pos += n;
    return 1;
}

static void wav_close(Media *m)
{
    free(m->rs);
}

const MReader mr_wav = {.name = "WAV", .probe = probe, .open = wav_open, .fill = fill, .close = wav_close};
