#include "mr_pes.h"
#include "../../../sys/include/endian_be.h"

static u32 be16(const u8 *p) { return p[0] * 256u + p[1]; }

typedef struct {
    u32 head, size;
    s64 pts;
    u32 first;
    u8 id, format, scrambled, mpeg1, pack;
} Packet;

static int probe(const u8 *p, u32 n, const char *ext)
{
    (void)ext;
    return n >= 4 && be32(p) == 0x1ba ? 85 : 0;
}

int pes_head(const u8 *p, u32 n, Pes *h)
{
    *h = (Pes){.pts = MP_NOPTS};
    if (n < 7) return 0;
    u32 i = 6, len;
    if ((p[i] & 0xc0) == 0x80) {
        if (n < 9) return 0;
        h->scrambled = p[6] & 0x30;
        len = p[7] & 0x80 ? 5 : 0;
        h->head = 9 + p[8];
        i = 9;
    } else {
        while (i < n && p[i] == 0xff) i++;
        if (i < n && (p[i] & 0xc0) == 0x40) i += 2;
        if (i >= n) return 0;
        len = p[i] >> 4 == 3 ? 10 : p[i] >> 4 == 2 ? 5 : 0;
        h->head = i + (len ? len : 1);
    }
    if (i + len > n) return 0;
    if (len)
        h->pts = ((s64)(p[i] & 14) << 29) |
                   ((be16(p + i + 1) >> 1) << 15) | (be16(p + i + 3) >> 1);
    return 1;
}

/* size includes the header. Leave id zero for packets we skip. */
static int packet(Mio *f, u64 pos, Packet *pkt)
{
    /* Prefix, up to 16 stuffing bytes, STD and both timestamps. */
    u64 left = f->size - pos;
    u32 n = left < 48 ? left : 48;
    const u8 *p = mio_at(f, pos, n);
    if (!p) return OS32_ERR_IO;
    *pkt = (Packet){.size = n, .pts = MP_NOPTS};
    if (n < 6) return 0;
    if (be32(p) >> 8 != 1 || p[3] < 0xba) {
        /* Keep three bytes if the next prefix straddles the read boundary. */
        n = f->base + f->len - pos;
        u32 next = start_code(p, n, 1);
        pkt->size = next == n && n < left ? n - 3 : next;
        return 0;
    }
    u8 id = p[3];
    if (id == 0xba) {
        if (n < 14 && (p[4] & 0x40)) return 0;
        pkt->pack = 1;
        pkt->mpeg1 = !(p[4] & 0x40);
        pkt->size = p[4] & 0x40 ? 14 + (p[13] & 7) : 12;
        return 0;
    }
    pkt->size = 6 + be16(p + 4);
    if (pkt->size > left) pkt->size = left;
    if (id != 0xbd && (id < 0xc0 || id > 0xef)) return 0;
    if (n > pkt->size) n = pkt->size;
    Pes h;
    if (!pes_head(p, n, &h)) return 0;
    pkt->head = h.head;
    pkt->scrambled = h.scrambled;
    if (pkt->head >= pkt->size) return 0;
    pkt->pts = h.pts;
    if (id == 0xbd) {
        if (pkt->head + 7 > n) return 0;
        const u8 *sub = p + pkt->head;
        id = sub[0];
        if ((id & 0xf8) != 0x80 && (id & 0xf8) != 0xa0) return 0;
        pkt->format = sub[5];
        u32 pointer = be16(sub + 2);
        pkt->first = pkt->head + 3 + pointer;
        pkt->head += id < 0xa0 ? 4 : 7;
        if (!pointer || pkt->first < pkt->head || pkt->first >= pkt->size)
            pkt->pts = MP_NOPTS;
    } else pkt->first = pkt->head;
    pkt->id = id;
    return 0;
}

static int stream_index(Ps *ps, u8 id)
{
    if (id && id == ps->id[0]) return 0;
    if (id && id == ps->id[1]) return 1;
    return -1;
}

static int identify(Media *m, u64 pos, Packet *pkt, MStream *s)
{
    u32 n = pkt->size - pkt->first;
    pos += pkt->first;
    if (pkt->id >= 0xe0) {
        while (n >= 12) {
            u32 take = n > 4096 ? 4096 : n;
            const u8 *p = mio_at(&m->f, pos, take);
            if (!p) return OS32_ERR_IO;
            u32 i = start_code(p, take, 0);
            while (i < take && p[i+3] != 0xb3)
                i = start_code(p, take, i + 4);
            if (i < take) {
                pos += i;
                n -= i;
                break;
            }
            pos += take - 3;
            n -= take - 3;
        }
        if (n < 12) return 0;
        if (n > 160) n = 160;
        const u8 *p = mio_at(&m->f, pos, n);
        if (!p) return OS32_ERR_IO;
        if (mpv_header(m, s, p, n)) return 0;
    } else if (pkt->id < 0xa0) {
        if (n < 8) return 0;
        const u8 *p = mio_at(&m->f, pos, 8);
        if (!p) return OS32_ERR_IO;
        if (!mx_audio_head(m, s, p, 8, MC_AC3)) return 0;
    } else if (pkt->id < 0xc0) {
        u32 bits = 16 + 4 * (pkt->format >> 6);
        u32 ch = (pkt->format & 7) + 1;
        if ((pkt->format & 0x20) || bits > 24 || ch > 2 || (bits == 20 && ch == 1))
            return 0;
        s->codec = MC_PCM;
        s->hz = pkt->format & 0x10 ? 96000 : 48000;
        s->bits = bits;
        s->ch = ch;
        s->be = 1;
        strcpy(m->info.a_name, "LPCM");
    } else {
        if (n > 4096) n = 4096;
        const u8 *p = mio_at(&m->f, pos, n);
        if (!p) return OS32_ERR_IO;
        s->pos = pos;
        if (!mx_audio_head(m, s, p, n, MC_MPA)) return 0;
        pos = s->pos;
    }
    s->pos = pos;
    s->start = pkt->pts;
    return 1;
}

s64 pes_usec(Ps *ps, s64 pts)
{
    return pts == MP_NOPTS ? MP_NOPTS : (pts - ps->base) * 100 / 9;
}

static int ps_open(Media *m)
{
    Ps *ps = calloc(1, sizeof(*ps));
    if (!ps) return OS32_ERR_NOSPC;
    m->rs = ps;
    Packet pkt;
    u64 size = m->f.size;
    ps->drop = ps->base = MP_NOPTS;
    u64 limit = 1u << 20;
    if (limit > size) limit = size;
    MStream best[2] = {0};
    u8 id[2] = {0};
    int mpeg1 = 0;
    for (u64 pos = 0; pos < limit; pos += pkt.size) {
        if (packet(&m->f, pos, &pkt)) return OS32_ERR_IO;
        if (!pos) mpeg1 = pkt.mpeg1;
        if (!pkt.id) continue;
        int audio = pkt.id < 0xe0;
        if (pkt.scrambled) {
            m->info.v_codec = m->info.a_codec = MC_OTHER;
            strcpy(m->info.v_name, "MPEG-PS");
            return OS32_ERR_NOSYS;
        }
        if (pkt.pts == MP_NOPTS) continue;
        /* DVD substream ids sort before MPEG audio in preference order. */
        if (id[audio] && (!audio || mpeg1 || pkt.id >= id[audio])) continue;
        MStream candidate = {0};
        int rc = identify(m, pos, &pkt, &candidate);
        if (rc < 0) return rc;
        if (!rc) continue;
        best[audio] = candidate;
        id[audio] = pkt.id;
        if (id[0] && (mpeg1 ? id[1] != 0 : id[1] == 0x80)) break;
    }
    for (int i = 0; i < 2; i++) {
        if (!id[i]) continue;
        if (ps->base == MP_NOPTS || best[i].start < ps->base) ps->base = best[i].start;
        ps->id[m->nst] = id[i];
        ps->first[m->nst] = best[i].pos;
        m->st[m->nst++] = best[i];
    }
    if (!m->nst) return OS32_ERR_IO;
    for (u32 i = 0; i < m->nst; i++) m->st[i].start = pes_usec(ps, m->st[i].start);
    s64 last = ps->base;
    for (u64 pos = size > 65536 ? size - 65536 : 0; pos < size; pos += pkt.size) {
        if (packet(&m->f, pos, &pkt)) return OS32_ERR_IO;
        if (stream_index(ps, pkt.id) >= 0 && pkt.pts > last) last = pkt.pts;
    }
    m->info.dur_ms = pes_usec(ps, last) / 1000;
    if (m->info.dur_ms) {
        u64 rate = size * 8000 / m->info.dur_ms;
        if (rate > 15000000) m->info.dur_ms = 0;
        else m->info.bitrate = rate;
    }
    return 0;
}

void pes_sound(Media *m, int i, s64 pts, u32 first)
{
    Ps *ps = m->rs;
    if (i >= 0 && i == m->ai && ps->drop != MP_NOPTS && pts != MP_NOPTS &&
        (pts >= ps->drop || pts < ps->drop - 90000)) {
        int k = m->vi >= 0 ? m->vi : m->ai;
        s64 t = pts < ps->drop - 90000 || pts > ps->drop + 900000
                ? m->now : pes_usec(ps, pts) + m->st[k].shift;
        m->st[i].pos = ps->pos + first;
        mx_audio_at(m, t);
        ps->drop = MP_NOPTS;
    }
}

static int fill(Media *m, int want)
{
    (void)want;
    Ps *ps = m->rs;
    Mio *f = &m->f;
    if (ps->pos >= f->size) return 2;
    Packet pkt;
    u64 end = 0;
    int added = 0;
    do {
        if (packet(f, ps->pos, &pkt)) return OS32_ERR_IO;
        if (!end) end = f->base + f->len;
        int i = stream_index(ps, pkt.id);
        if (i >= 0 && pkt.scrambled) return OS32_ERR_NOSYS;
        MStream *s = i >= 0 ? &m->st[i] : NULL;
        pes_sound(m, i, pkt.pts, pkt.first);
        if (s && s->used && !s->q.eof && ps->pos + pkt.size > s->pos) {
            /* media_unit can return a picture before the first sequence header. */
            if (ps->pos + pkt.head < s->pos) pkt.head = s->pos - ps->pos;
            u32 n = pkt.size - pkt.head;
            MQueue *q = &s->q;
            u8 *dst = mq_room(q, n);
            if (!dst) {
                m->full = i;
                return added;
            }
            if (mio_copy(f, ps->pos + pkt.head, dst, n)) return OS32_ERR_IO;
            mq_put(q, n, pes_usec(ps, pkt.pts), 0);
            q->mk[q->mw-1].pos = ps->pos;
            added = 1;
        }
        ps->pos += pkt.size;
    } while (ps->pos < end);
    return ps->pos >= f->size ? 2 : 1;
}

#define PS_RATE 750  /* bytes/ms at 6 Mbps */

static int ps_scan(Media *m, u64 g, u64 lim, int k, int key, Hit *h)
{
    Ps *ps = m->rs;
    Packet pkt;
    int aligned = 0;
    h->pts = MP_NOPTS;
    while (g < lim) {
        if (packet(&m->f, g, &pkt)) return OS32_ERR_IO;
        if (pkt.pack) aligned = 1;
        if (aligned && pkt.id == ps->id[k]) {
            if (pkt.pts != MP_NOPTS) h->pts = pkt.pts;
            h->packet = g;
            h->pos = g + pkt.first;
            if (!key || k == m->ai) {
                if (pkt.pts != MP_NOPTS && h->pos < lim) return 1;
            } else {
                u64 end = g + pkt.size;
                int rc = raw_key(m, g + pkt.head, end < lim ? end : lim, &h->pos);
                if (rc < 0 || rc == 1) return rc;
            }
        }
        g += pkt.size;
    }
    return lim == m->f.size ? 2 : 0;
}

static s64 clamp_pos(s64 pos, s64 top)
{
    return pos < 0 ? 0 : pos > top ? top : pos;
}

int pes_seek(Media *m, s64 us, int back, s64 *got, PesScan *scan)
{
    Ps *ps = m->rs;
    int k = m->vi >= 0 ? m->vi : m->ai;
    if (k < 0) return OS32_ERR_NOSYS;
    MStream *s = &m->st[k];
    if (!us) goto head;
    /* The file position and the time of the next picture to decode. */
    s64 size = m->f.size, from = s->q.mr < s->q.mw ? s->q.mk[s->q.mr].pos : ps->pos, top = size > 65536 ? size - 65536 : 0;
    s64 target = us - s->shift, now = m->now - s->shift, next_at = mx_at(m);
    s64 rate = mx_rate(m, from) / 1000;
    if (!rate) {
        rate = m->info.dur_ms ? size / m->info.dur_ms : PS_RATE;
        if (rate < 64) rate = PS_RATE;  /* below 0.5 Mbps: a timestamp jump inflated the length */
    }
    s64 origin_rate = rate;
    s64 delta = (us - next_at) / 1000 * rate;
    s64 initial = clamp_pos(from + delta, top), g = initial;
    s64 a = from, at = next_at - s->shift;
    int jump = 0;
    Hit h;
    for (int i = 0; i <= 3; i++) {
        int rc = scan(m, g, clamp_pos(g + 262144, size), k, 0, &h);
        if (rc < 0) return rc;
        if (rc != 1) break;
        s64 t = pes_usec(ps, h.pts);
        if (g == top && t < target) {
            g = size;
            break;
        }
        if (target - t >= -500000 && target - t <= 500000) break;
        /* Check the last estimate. A far seek may miss by more on a variable bitrate. */
        if (i == 3) {
            s64 off = target > t ? target - t : t - target;
            s64 far = us > m->now ? us - m->now : m->now - us;
            if (off > 5000000 && off > far / 2) jump = 1;
            break;
        }
        s64 dt = (t - at) / 1000;
        if (!dt || g == a) break;
        if ((g < a) != (dt < 0)) {
            jump = 1;
            break;
        }
        s64 next = (g - a) / dt;
        if (next * 32 < rate) {
            jump = 1;
            break;
        }
        rate = next;
        a = g;
        at = t;
        g = clamp_pos(g + (target - t) / 1000 * rate, top);
        if (back && g >= from) {
            g = initial;
            break;
        }
    }

    if (jump) g = initial;
    s64 lim = back ? from : size;
    if (!back && g < from) g = from;
    for (int i = 0; i < 2; i++) {
        int rc = scan(m, g, clamp_pos(g + MEDIA_KEYSPAN, lim), k, 1, &h);
        if (rc < 0) return rc;
        if (rc == 1) {
            s64 tk = h.pts == MP_NOPTS ? target : pes_usec(ps, h.pts);
            if (!back || tk < now - 1000000 || (s64)h.pos <= from + delta / 2) {
                *got = tk + s->shift;
                /* Across a timestamp jump, measure from the same byte as the seek. */
                int bad = back ? *got >= m->now || *got < us - 60000000
                               : *got <= m->now || *got > us + 60000000;
                if (jump || h.pts == MP_NOPTS || bad || *got < 0) {
                    *got = next_at + ((s64)h.pos - from) * 1000 / origin_rate;
                    if (*got < 0) *got = 0;
                }
                if (h.pts != MP_NOPTS) s->shift = *got - tk;
                ps->pos = h.packet;
                s->pos = h.pos;
                if (m->ai >= 0) {
                    ps->drop = h.pts;
                    m->st[m->ai].pos = h.pts == MP_NOPTS ? h.packet : m->f.size;
                }
                return 0;
            }
        }
        if (!back) {
            if (rc != 2) return OS32_ERR_NOSYS;
            ps->pos = size;
            ps->drop = MP_NOPTS;
            *got = us;
            return 1;
        }
        if (!g) break;
        lim = g;
        g = clamp_pos(g - MEDIA_KEYSPAN, top);
    }
head:
    for (u32 i = 0; i < m->nst; i++) m->st[i].pos = ps->first[i];
    s->shift = 0;
    ps->drop = MP_NOPTS;
    ps->pos = *got = 0;
    return 0;
}

static int ps_seek(Media *m, s64 us, int back, s64 *got)
{
    return pes_seek(m, us, back, got, ps_scan);
}

static void close_ps(Media *m)
{
    free(m->rs);
}

const MReader mr_ps = {"MPEG-PS", probe, ps_open, fill, ps_seek, close_ps};
