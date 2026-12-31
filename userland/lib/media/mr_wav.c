#include "media_int.h"
#include "../../../sys/include/endian_le.h"

static int probe(const u8 *p, u32 n, const char *ext)
{
    return n >= 12 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WAVE", 4) ? 100 : 0;
}

static int wav_open(Media *m)
{
    static const u8 pcm_guid[] = {1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
    MStream *s = m->st;
    u32 stride = 0, spb = 0;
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
            int valid_ch = s->ch == 1 || s->ch == 2;
            if (tag == 17 || tag == 2) {
                if (n < 20 || n > 4096 || !(p = mio_at(&m->f, off, n))) return OS32_ERR_IO;
                u8 *fmt = malloc(n);
                if (!fmt) return OS32_ERR_NOSPC;
                memcpy(fmt, p, n);
                free((void *)s->extra);
                s->extra = fmt;
                s->extra_len = n;
                m->nst = 1;
                s->codec = MC_ADPCM;
                strcpy(m->info.a_name, tag == 17 ? "IMA ADPCM" : "MS ADPCM");
                if (valid_ch) {
                    stride = le16_rd(p + 12);
                    u32 header = (tag == 17 ? 4 : 7) * s->ch;
                    spb = stride > header ? (stride - header) * 2 / s->ch + (tag == 17 ? 1 : 2) : 0;
                }
            } else {
                strcpy(m->info.a_name, pcm ? "PCM" : tag == 3 ? "Float" : "WAV");
                if (valid_ch) {
                    stride = s->ch * (s->bits / 8);
                    spb = 1;
                }
            }
        } else if (!memcmp(p, "data", 4)) {
            if (!s->codec) return OS32_ERR_IO;
            if (n == 0xffffffffu || n > m->f.size - off) n = m->f.size - off;
            if (stride && spb && s->hz) {
                n -= n % stride;
                m->info.dur_ms = n / stride * spb * 1000 / s->hz;
                m->info.bitrate = (u64)stride * 8 * s->hz / spb;
            }
            Wav *w = malloc(sizeof(*w));
            if (!w) return OS32_ERR_NOSPC;
            *w = (Wav){off, off + n, stride, spb};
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
    mq_put(&s->q, n, MP_NOPTS, 0);
    s->pos += n;
    return 1;
}

static int wav_seek(Media *m, s64 us, int back, s64 *got)
{
    Wav *w = m->rs;
    MStream *s = m->st;
    if (m->info.dur_ms && us / 1000 >= m->info.dur_ms) {
        s->pos = w->end;
        *got = us;
    } else {
        u64 block = us * s->hz / 1000000 / w->spb;
        u64 count = (w->end - w->start) / w->stride;
        if (block > count) block = count;
        s->pos = w->start + block * w->stride;
        *got = block * w->spb * 1000000 / s->hz;
    }
    return 0;
}

static void wav_close(Media *m)
{
    free(m->rs);
}

const MReader mr_wav = {.name = "WAV", .probe = probe, .open = wav_open, .fill = fill, .seek = wav_seek, .close = wav_close};
