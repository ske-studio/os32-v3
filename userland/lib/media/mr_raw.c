#include "media_int.h"
#include "minimp3.h"
#include "ac3.h"
#include "../../../sys/include/endian_le.h"
#include "../../../sys/include/endian_be.h"
#include <strings.h>

typedef struct {
    u64 first, start;
    u32 total, kbps, nframes;
    u8 toc[100], has_toc, ac3, fscod;
} Raw;

static int first_frame(const u8 *p, u32 n, mp3dec_frame_info_t *f)
{
    mp3dec_t dec;
    mp3dec_init(&dec);
    return mp3dec_decode_frame(&dec, p, n, NULL, f);
}

const u32 aac_rates[12] = {96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000};

int adts_header(const u8 *p, u32 n, Adts *h)
{
    if (n < 7 || ((be32(p) >> 16) & 0xfff6) != 0xfff0) return 0;
    h->head = p[1] & 1 ? 7 : 9;
    h->type = (p[2] >> 6) + 1;
    h->rate = (p[2] >> 2) & 15;
    h->ch = ((p[2] & 1) << 2) | (p[3] >> 6);
    h->size = (be32(p + 2) >> 5) & 8191;
    return h->size > h->head;
}

u32 adts_sync(const u8 *p, u32 n, Adts *h)
{
    Adts next;
    const u8 *q = p, *end = p + n;
    while ((q = memchr(q, 0xff, end - q))) {
        if (adts_header(q, end - q, h) && h->size <= end - q &&
            adts_header(q + h->size, end - q - h->size, &next)) return q - p;
        q++;
    }
    return n;
}

static int probe(const u8 *p, u32 n, const char *ext)
{
    if (n >= 4 && be32(p) == 0x1b3) return 85;
    Ac3Hdr h;
    if (ac3_header(p, n, &h) && (h.size + 2 > n ||
        (p[h.size] == 0x0b && p[h.size + 1] == 0x77))) return 80;
    if (n >= 3 && !memcmp(p, "ID3", 3)) return 90;
    mp3dec_frame_info_t f;
    Adts a;
    if ((n >= 4 && !memcmp(p, "ADIF", 4)) ||
        (n && *p == 0xff && !adts_sync(p, n, &a))) return 70;
    int samples = first_frame(p, n, &f);
    if (samples && !f.frame_offset) return 60;
    if (!strcasecmp(ext, ".aac") && adts_sync(p, n, &a) < n) return 40;
    if (!samples) return 0;
    return !strcasecmp(ext, ".mp1") || !strcasecmp(ext, ".mp2") ||
           !strcasecmp(ext, ".mp3") ? 40 : 0;
}

static int bounds(Mio *f, u64 *start, u64 *end)
{
    const u8 *p;
    while (*start + 10 <= *end) {
        p = mio_at(f, *start, 10);
        if (!p) return OS32_ERR_IO;
        if (memcmp(p, "ID3", 3)) break;
        u32 size = (p[6] << 21) | (p[7] << 14) | (p[8] << 7) | p[9];
        *start += size + ((p[5] & 16) ? 20 : 10);
    }
    if (*end >= 128) {
        p = mio_at(f, *end - 128, 128);
        if (!p) return OS32_ERR_IO;
        if (!memcmp(p, "TAG", 3)) *end -= 128;
    }
    if (*end >= 32) {
        p = mio_at(f, *end - 32, 32);
        if (!p) return OS32_ERR_IO;
        if (!memcmp(p, "APETAGEX", 8)) {
            u64 size = le32_rd(p + 12);
            if (le32_rd(p + 20) >> 31) size += 32;
            if (size > *end) return OS32_ERR_IO;
            *end -= size;
        }
    }
    return *start < *end ? 0 : OS32_ERR_IO;
}

static int tagged(const u8 *p, u32 n, int ch, u32 *frames, Raw *r)
{
    unsigned off = 4 + ((p[1] & 8) ? (ch == 2 ? 32 : 17) : (ch == 2 ? 17 : 9));
    unsigned last = off + ((p[1] & 1) ? 0 : 2);
    for (; off <= last && off + 12 <= n; off += 2) {
        if (!memcmp(p + off, "Xing", 4) || !memcmp(p + off, "Info", 4)) {
            u32 flags = be32(p + off + 4), next = off + 8;
            if (flags & 1) {
                *frames = be32(p + next);
                next += 4;
            }
            if ((flags & 4) && !memcmp(p + off, "Xing", 4)) {
                if ((flags & 2) && next + 4 <= n) {
                    r->total = be32(p + next);
                    next += 4;
                }
                if (next + sizeof(r->toc) <= n) {
                    memcpy(r->toc, p + next, sizeof(r->toc));
                    r->has_toc = 1;
                }
            }
            return 1;
        }
    }
    if (n < 54 || memcmp(p + 36, "VBRI", 4)) return 0;
    *frames = be32(p + 50);
    return 1;
}

int mpv_header(Media *m, MStream *s, const u8 *p, u32 n)
{
    static const u16 aspect[] = {10000,6735,7031,7615,8055,8437,8935,
                                 9157,9815,10255,10695,10950,11575,12015};
    static const u16 fps[] = {23976,24000,25000,29970,30000,50000,59940,60000};
    if (!p || n < 12 || be32(p) != 0x1b3) return OS32_ERR_IO;
    s->w = p[4] * 16 + (p[5] >> 4);
    s->h = (p[5] & 15) * 256 + p[6];
    u32 par = p[7] >> 4, rate = p[7] & 15;
    if (!par || par > 14 || !rate || rate > 8 || s->w < 2 || s->h < 2) return OS32_ERR_IO;
    s->par_n = 10000;
    s->par_d = aspect[par-1];
    s->fps1000 = fps[rate-1];
    /* Each optional quantization matrix adds 64 bytes. */
    u32 end = 12 + ((p[11] & 2) ? 64 : 0);
    if (end <= n && (p[end-1] & 1)) end += 64;
    int ext = end + 4 <= n && be32(p + end) == 0x1b5;
    if (ext) {
        if (end + 10 > n || p[end+4] >> 4 != 1 || par > 4) return OS32_ERR_IO;
        const u8 *x = p + end + 4;
        s->ilace = !(x[1] & 8);
        if (((x[1] >> 1) & 3) != 1) s->why = MW_UNKNOWN;
        s->w |= (((x[1] & 1) << 1) | (x[2] >> 7)) << 12;
        s->h |= ((x[2] >> 5) & 3) << 12;
        s->fps1000 = s->fps1000 * (1 + ((x[5] >> 5) & 3)) / (1 + (x[5] & 31));
        static const u16 num[] = {0,1,4,16,221}, den[] = {0,1,3,9,100};
        s->par_n = par == 1 ? 1 : num[par] * s->h;
        s->par_d = par == 1 ? 1 : den[par] * s->w;
    }
    if (ext) end += 10;
    if (end <= n) {
        memcpy(s->seq, p, end);
        s->seq_len = end;
    }
    s->period = 1000000000 / s->fps1000;
    s->codec = ext ? MC_MPEG2 : MC_MPEG1;
    strcpy(m->info.v_name, ext ? "MPEG-2" : "MPEG-1");
    s->cut = 1;
    return 0;
}

/* Keep eight bytes for a picture coding extension across a window edge. */
static int video_rate(Mio *f, const MStream *s, unsigned long *rate)
{
    u32 limit = f->size < 512 * 1024 ? f->size : 512 * 1024;
    u64 base = (f->size - limit) / 2;
    u32 fields = 0;
    int picture = 0;
    for (u32 off = 0; off < limit;) {
        u32 n = limit - off;
        if (n > sizeof(f->buf)) n = sizeof(f->buf);
        const u8 *p = mio_at(f, base + off, n);
        if (!p) return OS32_ERR_IO;
        u32 end = off + n == limit ? n : n - 8;
        u32 i = 0;
        while ((i = start_code(p, n, i)) < end) {
            if (!p[i+3]) {
                fields += 2;  /* MPEG-1 has no picture coding extension. */
                picture = 1;
            } else if (picture && p[i+3] == 0xb5 && i + 8 <= n && p[i+4] >> 4 == 8) {
                fields = fields - 2 + mpv_fields(s, p[i+6] & 3, p[i+7]);
                picture = 0;
            }
            i += 4;
        }
        off += end;
    }
    /* Two fields per frame, eight bits per byte, fps1000 in millihertz. */
    if (fields >= 2) *rate = (u64)limit * 16 * s->fps1000 / (fields * 1000);
    return 0;
}

static int raw_video(Media *m, MStream *s)
{
    u32 n = m->f.size < 160 ? m->f.size : 160;
    const u8 *p = mio_at(&m->f, 0, n);
    if (mpv_header(m, s, p, n)) return OS32_ERR_IO;
    m->nst = 1;
    u32 bits = be32(p + 8) >> 14;
    if (bits && bits != 0x3ffff) m->info.bitrate = bits * 400;
    if (video_rate(&m->f, s, &m->info.bitrate)) return OS32_ERR_IO;
    if (m->info.bitrate) {
        m->info.dur_ms = m->f.size * 8000 / m->info.bitrate;
        m->info.frames = (u64)m->info.dur_ms * s->fps1000 / 1000000;
    }
    return 0;
}

int adts_config(Media *m, MStream *s, Adts h)
{
    u8 *extra = malloc(2);
    if (!extra) return OS32_ERR_NOSPC;
    extra[0] = (h.type << 3) | (h.rate >> 1);
    extra[1] = (h.rate << 7) | (h.ch << 3);
    s->extra = extra;
    s->extra_len = 2;
    s->codec = MC_AAC;
    s->hz = h.rate < 12 ? aac_rates[h.rate] : 0;
    s->ch = h.ch == 7 ? 8 : h.ch;
    strcpy(m->info.a_name, "AAC");
    return 1;
}

static int raw_aac(Media *m, MStream *s, const u8 *p, u32 n, u64 end, Adts h)
{
    Raw *r = calloc(1, sizeof(*r));
    if (!r) return OS32_ERR_NOSPC;
    m->rs = r;
    int rc = adts_config(m, s, h);
    if (rc < 0) return rc;
    m->nst = 1;
    strcpy(m->info.container, "AAC");
    r->start = s->pos;
    m->f.size = end;
    u32 bytes = 0, frames = 0;
    while (adts_header(p + bytes, n - bytes, &h) && h.size <= n - bytes) {
        bytes += h.size;
        frames++;
    }
    if (s->hz && frames) {
        u64 count = (end - s->pos) * frames / bytes;
        m->info.dur_ms = count * 1024000 / s->hz;
        m->info.bitrate = (u64)bytes * 8 * s->hz / (frames * 1024);
    }
    return 0;
}

static int raw_open(Media *m)
{
    MStream *s = m->st;
    u64 end = m->f.size;
    Ac3Hdr h;
    const u8 *head = mio_at(&m->f, 0, 8);
    if (head && be32(head) == 0x1b3) return raw_video(m, s);
    if (head && ac3_header(head, 8, &h)) {
        static const u8 channels[] = {2,1,2,3,3,4,4,5};
        m->nst = 1;
        s->pos = 0;
        s->hz = h.hz;
        s->ch = channels[h.acmod] + h.lfeon;
        strcpy(m->info.container, h.kind == 1 ? "AC-3" : "E-AC-3");
        strcpy(m->info.a_name, m->info.container);
        if (h.bsid > 8) {
            s->codec = MC_OTHER;
            return 0;
        }
        Raw *r = calloc(1, sizeof(*r));
        if (!r) return OS32_ERR_NOSPC;
        m->rs = r;
        s->codec = MC_AC3;
        r->ac3 = 1;
        r->fscod = h.fscod;
        r->kbps = h.kbps;
        r->nframes = (end + 2) * h.hz / (h.kbps * 192000);
        m->info.dur_ms = (u64)r->nframes * 1536000 / h.hz;
        m->info.bitrate = h.kbps * 1000;
        return 0;
    }
    if (bounds(&m->f, &s->pos, &end)) return OS32_ERR_IO;
    u64 left = end - s->pos;
    u32 n = left < sizeof(m->f.buf) ? left : sizeof(m->f.buf);
    const u8 *p = mio_at(&m->f, s->pos, n);
    if (!p) return OS32_ERR_IO;
    mp3dec_frame_info_t f;
    if (n >= 4 && !memcmp(p, "ADIF", 4)) {
        m->nst = 1;
        s->codec = MC_OTHER;
        strcpy(m->info.container, "AAC");
        strcpy(m->info.a_name, "AAC ADIF");
        return 0;
    }
    Adts a;
    if (adts_header(p, n, &a) && !adts_sync(p, n, &a)) return raw_aac(m, s, p, n, end, a);
    int samples = first_frame(p, n, &f);
    if (!samples || f.frame_offset) {
        u32 at = adts_sync(p, n, &a);
        if (at < n && (!samples || at < (u32)f.frame_offset)) {
            s->pos += at;
            return raw_aac(m, s, p + at, n - at, end, a);
        }
    }
    if (!samples) return OS32_ERR_IO;
    s->pos += f.frame_offset;
    s->codec = MC_MPA;
    s->hz = f.hz;
    s->ch = f.channels;
    m->nst = 1;
    strcpy(m->info.a_name, "MP1");
    m->info.a_name[2] = '0' + f.layer;
    Raw *r = calloc(1, sizeof(*r));
    if (!r) return OS32_ERR_NOSPC;
    m->rs = r;
    r->first = s->pos;
    r->total = end - r->first;
    u32 frames = 0, bytes = f.frame_bytes - f.frame_offset;
    if (f.layer == 3 && tagged(p + f.frame_offset, bytes, f.channels, &frames, r))
        s->pos += bytes;
    r->start = s->pos;
    u64 bits_ms = (end - s->pos) * 8000;
    if (frames) {
        u64 ms = (u64)frames * samples * 1000 / s->hz;
        m->info.dur_ms = ms;
        m->info.bitrate = bits_ms / ms;
    } else {
        u32 rate = f.bitrate_kbps * 1000;
        if (!rate) rate = (u64)bytes * 8 * s->hz / samples;
        m->info.bitrate = rate;
        m->info.dur_ms = bits_ms / rate;
    }
    m->f.size = end;  /* 以後は音の終端まで */
    return 0;
}

static int fill(Media *m, int want)
{
    MStream *s = &m->st[want];
    u64 left = m->f.size - s->pos;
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

/* Also used within a single video PES payload. */
int raw_key(Media *m, u64 g, u64 lim, u64 *key_pos)
{
    while (g + 4 <= lim) {
        u32 n = lim - g < 4096 ? lim - g : 4096;
        const u8 *p = mio_at(&m->f, g, n);
        if (!p) return OS32_ERR_IO;
        u32 i = mpv_key(p, n);
        if (i < n) {
            *key_pos = g + i;
            return 1;
        }
        g += n - 3;
    }
    return lim == m->f.size ? 2 : 0;
}

static int raw_seek(Media *m, s64 us, int back, s64 *got)
{
    if (m->st->cut) {
        if (us) {
            s64 from = m->st->pos - (m->st->q.w - m->st->q.r);
            s64 rate = mx_rate(m, from);
            if (!rate) rate = m->info.bitrate / 8;
            if (!rate) return OS32_ERR_NOSYS;
            s64 delta = (us - mx_at(m)) / 1000 * rate / 1000;
            s64 g = from + delta, lim = back ? from : (s64)m->f.size;
            for (int i = 0; i < 2; i++) {
                if (g < 0) g = 0;
                if (g > lim) g = lim;
                u64 pos;
                int rc = raw_key(m, g, lim - g < MEDIA_KEYSPAN ? lim : g + MEDIA_KEYSPAN, &pos);
                if (rc < 0) return rc;
                if (rc == 1 && (!back || (s64)pos <= from + delta / 2)) {
                    m->st->pos = pos;
                    *got = mx_at(m) + ((s64)pos - from) * 1000000 / rate;
                    if (*got < 0) *got = 0;
                    return 0;
                }
                if (!back) {
                    if (rc != 2) return OS32_ERR_NOSYS;
                    m->st->pos = lim;
                    *got = us;
                    return 1;
                }
                if (!g) break;
                lim = g;
                g -= MEDIA_KEYSPAN;
            }
        }
        m->st->pos = *got = 0;
        return 0;
    }
    Raw *r = m->rs;
    u64 end = m->f.size, dur = m->info.dur_ms, pos;
    if (r->ac3) {
        u32 hz = m->st->hz;
        u64 k = us * hz / 1536000000;
        if (k >= r->nframes) {
            m->st->pos = end;
            *got = us;
        } else {
            pos = k * r->kbps * 192000 / hz;
            /* 44.1 kHz は大小の枠が混じるので直前から同期を探す。 */
            if (r->fscod == 1 && k) pos = (pos & ~(u64)1) - 2;
            m->st->pos = pos;
            *got = k * 1536000000 / hz;
        }
        return 0;
    }
    if (!us) pos = r->start;
    else if (!dur) return OS32_ERR_NOSYS;
    else if (us / 1000 >= dur) pos = end;
    else if (r->has_toc) {
        u32 x = us * 25600 / (dur * 1000), i = x / 256;
        int a = r->toc[i], b = i == 99 ? 256 : r->toc[i + 1];
        pos = r->first + (u64)r->total * (a * 256 + (b - a) * (int)(x % 256)) / 65536;
        if (pos < r->start) pos = r->start;
        if (pos > end) pos = end;
    } else pos = r->start + (end - r->start) * (us / 1000) / dur;
    m->st->pos = pos;
    *got = us;
    return 0;
}

static void raw_close(Media *m)
{
    free(m->rs);
}

const MReader mr_raw = {.name = "MPEG", .probe = probe, .open = raw_open,
                        .fill = fill, .seek = raw_seek, .close = raw_close};
