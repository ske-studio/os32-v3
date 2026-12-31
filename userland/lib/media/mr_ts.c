#include "mr_pes.h"
#include "../../../sys/include/endian_be.h"

typedef struct {
    Ps ps;
    u32 size, lead;
} Ts;

typedef struct {
    const u8 *p;
    u32 id, off;
    int start, scrambled;
    s64 pts;
} Bundle;

static u32 ts_sync(const u8 *p, u32 n, u32 *lead)
{
    static const u32 sizes[] = {188, 192, 204};
    for (int i = 0; i < 3; i++) {
        u32 step = sizes[i], j = 0;
        while (j < step && j + 4 * step < n) {
            const u8 *q = memchr(p + j, 0x47, step - j);
            if (!q) break;
            j = q - p;
            if (j + 4 * step >= n) break;
            if (q[step] == 0x47 && q[2*step] == 0x47 &&
                q[3*step] == 0x47 && q[4*step] == 0x47) {
                *lead = j;
                return step;
            }
            j++;
        }
    }
    return 0;
}

static int probe(const u8 *p, u32 n, const char *ext)
{
    u32 lead;
    (void)ext;
    return ts_sync(p, n, &lead) ? 75 : 0;
}

/* pos points at the sync byte, including on M2TS. Leave it there for a full queue. */
static int bundle(Media *m, u64 *pos, u64 lim, Bundle *b)
{
    Ts *ts = m->rs;
    Mio *f = &m->f;
    while (*pos + 188 <= lim) {
        const u8 *p = mio_at(f, *pos, 188);
        if (!p) return OS32_ERR_IO;
        u32 word = be32(p);
        if (word >> 24 != 0x47) {
            if (*pos + ts->size >= lim) break;
            p = mio_at(f, *pos, ts->size + 1);
            if (!p) return OS32_ERR_IO;
            u64 end = f->base + f->len;
            if (end > lim) end = lim;
            u32 n = end - *pos - ts->size;
            const u8 *q = memchr(p, 0x47, n);
            *pos += q ? (u32)(q - p) : n;
            if (q && q[ts->size] != 0x47) (*pos)++;
            continue;
        }
        u32 off = word & 0x20 ? 5 + p[4] : 4;
        if (!(word & 0x800000) && (word & 0x10) && off < 188) {
            *b = (Bundle){p, word >> 8 & 0x1fff, off, word & 0x400000, word & 0xc0, MP_NOPTS};
            return 1;
        }
        *pos += ts->size;
    }
    return 0;
}

static int payload(Bundle *b)
{
    if (!b->start) return 1;
    Pes h;
    const u8 *p = b->p + b->off;
    u32 n = 188 - b->off;
    if (n < 4 || be32(p) >> 8 != 1 || !pes_head(p, n, &h) || h.head >= n) return 0;
    b->off += h.head;
    b->pts = h.pts;
    b->scrambled |= h.scrambled;
    return 1;
}

typedef struct {
    u32 id, type, codec;
    u64 first;  /* lim until the first usable PES */
    int scrambled;
} Track;

static u32 field(const u8 *p, u32 mask)
{
    return (p[0] * 256u + p[1]) & mask;
}

/* At most (184 - pointer - PMT header - CRC) / 5 entries in one packet. */
static int ts_tables(Media *m, u64 lim, Track *tracks)
{
    Ts *ts = m->rs;
    u32 pid = 0;
    Bundle b;
    for (u64 pos = ts->lead; bundle(m, &pos, lim, &b) == 1; pos += ts->size) {
        if (b.id != pid || !b.start) continue;
        u32 off = b.off + 1 + b.p[b.off];
        if (off + 3 > 188) break;
        const u8 *p = b.p + off;
        if (*p != (pid ? 2 : 0)) continue;
        u32 len = 3 + field(p + 1, 4095);
        if (off + len > 188 || len < 16) break;
        len -= 4;  /* CRC */
        if (!pid) {
            for (u32 j = 8; j + 4 <= len; j += 4)
                if (p[j] || p[j+1]) {
                    pid = field(p + j + 2, 8191);
                    break;
                }
            continue;
        }
        int count = 0;
        for (u32 j = 12 + field(p + 10, 4095); j + 5 <= len; j += 5 + field(p + j + 3, 4095)) {
            u32 type = p[j], codec = MC_OTHER;
            switch (type) {
            case 1: case 2: codec = MC_MPEG2; break;
            case 3: case 4: codec = MC_MPA; break;
            case 0x81: codec = MC_AC3; break;
            case 0x0f: case 0x11: codec = MC_AAC; break;
            case 0x1b: codec = MC_H264; break;
            }
            tracks[count++] = (Track){.id = field(p + j + 1, 8191), .type = type,
                                      .codec = codec, .first = lim};
        }
        return count;
    }
    return 0;
}

static int scrambled(Media *m)
{
    m->info.v_codec = m->info.a_codec = MC_OTHER;
    strcpy(m->info.v_name, "MPEG-TS");
    return OS32_ERR_NOSYS;
}

/* A complete MPEG audio frame can span several transport packets. */
static int identify(Media *m, Track *t, int video, u64 lim)
{
    Ts *ts = m->rs;
    Ps *ps = &ts->ps;
    if (t->scrambled) return scrambled(m);
    if (t->codec == MC_OTHER) {
        static const char hex[] = "0123456789ABCDEF";
        char name[] = {'0','x',hex[t->type >> 4],hex[t->type & 15],0};
        mx_other(m, video, MC_OTHER, MW_UNKNOWN, name);
        return 0;
    }
    if (t->first == lim) return 0;
    Bundle b;
    u64 pos = t->first;
    if (bundle(m, &pos, lim, &b) != 1 || !payload(&b)) return OS32_ERR_IO;
    MStream *s = &m->st[m->nst];
    s->pos = pos + b.off;
    s->start = b.pts;
    s->codec = t->codec;
    if (t->codec == MC_H264) strcpy(m->info.v_name, "H.264");
    else if (t->codec == MC_AAC) strcpy(m->info.a_name, "AAC");
    else if (video) {
        if (mpv_header(m, s, b.p + b.off, 188 - b.off)) return OS32_ERR_IO;
    } else {
        u8 buf[4096];
        u32 n = 0;
        b.start = 0;  /* First PES header already consumed. */
        for (;;) {
            if (b.id == t->id && payload(&b)) {
                u32 take = 188 - b.off;
                if (take > sizeof(buf) - n) take = sizeof(buf) - n;
                memcpy(buf + n, b.p + b.off, take);
                n += take;
                if (n == sizeof(buf) || (t->codec == MC_AC3 && n >= 8)) break;
            }
            pos += ts->size;
            int rc = bundle(m, &pos, lim, &b);
            if (rc < 0) return rc;
            if (!rc) break;
        }
        if (!mx_audio_head(m, s, buf, n, t->codec)) return OS32_ERR_IO;
    }
    if (ps->base == MP_NOPTS || s->start < ps->base) ps->base = s->start;
    ps->id[m->nst] = t->id;
    ps->first[m->nst++] = s->pos;
    return 0;
}

/* Start on the original grid. bundle() handles a splice that shifted it. */
static u64 aligned(Ts *ts, u64 pos)
{
    if (pos <= ts->lead) return ts->lead;
    u32 rem = (pos - ts->lead) % ts->size;
    return rem ? pos + ts->size - rem : pos;
}

static int ts_open(Media *m)
{
    Ts *ts = calloc(1, sizeof(*ts));
    if (!ts) return OS32_ERR_NOSPC;
    m->rs = ts;
    Ps *ps = &ts->ps;
    ps->base = ps->drop = MP_NOPTS;
    u64 size = m->f.size, lim = size < (1u << 20) ? size : (1u << 20);
    ts->size = ts_sync(m->f.buf, m->f.len < 4096 ? m->f.len : 4096, &ts->lead);
    if (!ts->size) return OS32_ERR_IO;
    Track tracks[34], *pick[2] = {0};
    int count = ts_tables(m, lim, tracks);
    if (!count) return OS32_ERR_IO;
    Bundle b;
    int rc;
    for (u64 pos = ts->lead; (rc = bundle(m, &pos, lim, &b)) > 0; pos += ts->size) {
        for (int i = 0; i < count; i++) {
            Track *t = &tracks[i];
            if (b.id != t->id) continue;
            if (b.scrambled) t->scrambled = 1;
            if (!b.start || t->first != lim || !payload(&b)) break;
            if (b.scrambled) t->scrambled = 1;
            if (b.pts == MP_NOPTS) break;
            const u8 *p = b.p + b.off;
            if (t->codec == MC_MPEG2 && (b.off + 12 > 188 || be32(p) != 0x1b3)) break;
            if (t->type == 6 && b.off + 2 <= 188 && field(p, 65535) == 0xb77)
                t->codec = MC_AC3;
            t->first = pos;
            break;
        }
    }
    if (rc < 0) return rc;
    for (int i = 0; i < count; i++) {
        Track *t = &tracks[i];
        int audio = t->type != 1 && t->type != 2 && t->type != 0x1b &&
                    t->type != 0x10 && t->type != 0x24;
        if (!pick[audio] || (audio && !mx_known(pick[1]->codec) && mx_known(t->codec)))
            pick[audio] = t;
    }
    for (int i = 0; i < 2; i++) {
        if (!pick[i]) continue;
        rc = identify(m, pick[i], !i, lim);
        if (rc) return rc;
    }
    if (!m->nst) return m->info.v_codec || m->info.a_codec ? OS32_ERR_NOSYS : OS32_ERR_IO;
    for (u32 i = 0; i < m->nst; i++) m->st[i].start = pes_usec(ps, m->st[i].start);
    s64 last = ps->base;
    for (u64 pos = aligned(ts, size > 65536 ? size - 65536 : 0);
         (rc = bundle(m, &pos, size, &b)) > 0; pos += ts->size) {
        if (b.start && (b.id == ps->id[0] || b.id == ps->id[1]) &&
            payload(&b) && b.pts > last) last = b.pts;
    }
    if (rc < 0) return rc;
    m->info.dur_ms = pes_usec(ps, last) / 1000;
    if (m->info.dur_ms) {
        u64 rate = size * 8000 / m->info.dur_ms;
        if (rate > 15000000) m->info.dur_ms = 0;
        else m->info.bitrate = rate;
    }
    ps->pos = ts->lead;
    return 0;
}

static int ts_fill(Media *m, int want)
{
    (void)want;
    Ts *ts = m->rs;
    Ps *ps = &ts->ps;
    Mio *f = &m->f;
    if (!ps->pos) ps->pos = ts->lead;
    u64 end = 0;
    int added = 0;
    Bundle b;
    do {
        int rc = bundle(m, &ps->pos, f->size, &b);
        if (rc <= 0) return rc ? rc : 2;
        if (!end) end = f->base + f->len;
        for (u32 i = 0; i < m->nst; i++) {
            MStream *s = &m->st[i];
            if (b.id != ps->id[i]) continue;
            if (b.scrambled) return OS32_ERR_NOSYS;
            if (!s->used || s->q.eof || !payload(&b)) break;
            if (b.scrambled) return OS32_ERR_NOSYS;
            if (b.start) pes_sound(m, i, b.pts, b.off);
            if (ps->pos + 188 <= s->pos) break;
            if (ps->pos + b.off < s->pos) b.off = s->pos - ps->pos;
            MQueue *q = &s->q;
            u32 n = 188 - b.off;
            u8 *dst = mq_room(q, n);
            if (!dst) {
                m->full = i;
                return added;
            }
            memcpy(dst, b.p + b.off, n);
            /* The decoder may have consumed the whole prefix at a window boundary. */
            if (b.start || q->mw == q->mr) mq_put(q, n, pes_usec(ps, b.pts), 0);
            else {
                q->mk[q->mw-1].len += n;
                q->w += n;
            }
            added = 1;
            break;
        }
        ps->pos += ts->size;
    } while (ps->pos + 188 <= end);
    return ps->pos + 188 > f->size ? 2 : 1;
}

static int ts_scan(Media *m, u64 g, u64 lim, int k, int key, Hit *h)
{
    Ts *ts = m->rs;
    Bundle b;
    h->pts = MP_NOPTS;
    int rc;
    for (g = aligned(ts, g); (rc = bundle(m, &g, lim, &b)) > 0; g += ts->size) {
        if (b.id != ts->ps.id[k] || !b.start || !payload(&b)) continue;
        if (b.pts != MP_NOPTS) h->pts = b.pts;
        h->packet = g;
        h->pos = g + b.off;
        if (!key || k == m->ai) {
            if (b.pts != MP_NOPTS) return 1;
        } else {
            rc = raw_key(m, h->pos, g + 188, &h->pos);
            if (rc < 0 || rc == 1) return rc;
        }
    }
    if (rc < 0) return rc;
    return lim == m->f.size ? 2 : 0;
}

static int ts_seek(Media *m, s64 us, int back, s64 *got)
{
    return pes_seek(m, us, back, got, ts_scan);
}

static void ts_close(Media *m)
{
    free(m->rs);
}

const MReader mr_ts = {"MPEG-TS", probe, ts_open, ts_fill, ts_seek, ts_close};
