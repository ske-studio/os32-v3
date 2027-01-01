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
    int audio, seen, scrambled;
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
            int audio = 1;
            switch (type) {
            case 1: case 2: audio = 0; codec = MC_MPEG2; break;
            case 3: case 4: codec = MC_MPA; break;
            case 0x81: codec = MC_AC3; break;
            case 0x0f: codec = MC_AAC; break;
            case 0x11: break;
            case 0x1b: audio = 0; codec = MC_H264; break;
            case 0x10: case 0x24: audio = 0; break;
            case 6: case 0x80:
            case 0x82: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
            case 0xa1: case 0xa2: break;
            default: continue;
            }
            tracks[count++] = (Track){.id = field(p + j + 1, 8191), .type = type,
                                      .codec = codec, .audio = audio};
        }
        return count;
    }
    return 0;
}

/* The first PES header is already consumed. Gather the elementary stream
 * across packet boundaries, including a split sequence extension. */
static int identify(Media *m, Track *t, u64 pos, u64 lim, Bundle b)
{
    Ts *ts = m->rs;
    Ps *ps = &ts->ps;
    MStream *s = &m->st[m->nst];
    *s = (MStream){.pos = pos + b.off, .start = b.pts, .codec = t->codec};
    if (t->codec == MC_H264) strcpy(m->info.v_name, "H.264");
    else {
        u8 buf[4096];
        u32 n = 0, need = !t->audio ? 160 : t->codec == MC_AC3 ? 8 : sizeof(buf);
        b.start = 0;
        for (;;) {
            if (b.id == t->id && payload(&b)) {
                u32 take = 188 - b.off;
                if (take > need - n) take = need - n;
                memcpy(buf + n, b.p + b.off, take);
                n += take;
                if (n == need) break;
            }
            pos += ts->size;
            int rc = bundle(m, &pos, lim, &b);
            if (rc < 0) return rc;
            if (!rc) break;
        }
        if (!t->audio) {
            if (mpv_header(m, s, buf, n)) return 0;
        } else {
            int rc = mx_audio_head(m, s, buf, n, t->codec);
            if (rc < 0) return rc;
            if (!rc) {
                t->codec = MC_OTHER;
                return 0;
            }
        }
    }
    if (ps->base == MP_NOPTS || s->start < ps->base) ps->base = s->start;
    ps->id[m->nst] = t->id;
    ps->first[m->nst++] = s->pos;
    return 1;
}

/* Start on the original grid. bundle() handles a splice that shifted it. */
static u64 aligned(Ts *ts, u64 pos)
{
    if (pos <= ts->lead) return ts->lead;
    u32 rem = (pos - ts->lead) % ts->size;
    return rem ? pos + ts->size - rem : pos;
}

/* A kind still lacks a stream, and an announced PID of it has not shown up yet. */
static int waiting(const Track *t, int count, const int *found)
{
    while (count--)
        if (!found[t[count].audio] && !t[count].seen) return 1;
    return 0;
}

static int ts_open(Media *m)
{
    Ts *ts = calloc(1, sizeof(*ts));
    if (!ts) return OS32_ERR_NOSPC;
    m->rs = ts;
    Ps *ps = &ts->ps;
    ps->base = ps->drop = MP_NOPTS;
    u64 size = m->f.size, lim = size < MEDIA_KEYSPAN ? size : MEDIA_KEYSPAN;
    ts->size = ts_sync(m->f.buf, m->f.len < 4096 ? m->f.len : 4096, &ts->lead);
    if (!ts->size) return OS32_ERR_IO;
    Track tracks[34], *fallback[2] = {0};
    int count = ts_tables(m, lim, tracks);
    if (!count) return OS32_ERR_IO;
    /* Keep an announced PID only until a live one of that kind appears. */
    for (int i = 0; i < count; i++) {
        Track *t = &tracks[i];
        if (t->type != 6 && !fallback[t->audio]) fallback[t->audio] = t;
    }
    int found[2] = {0}, locked = 0;
    Bundle b;
    int rc = 0;
    for (u64 pos = ts->lead; waiting(tracks, count, found) && (rc = bundle(m, &pos, lim, &b)) > 0; pos += ts->size) {
        for (int i = 0; i < count; i++) {
            Track *t = &tracks[i];
            if (b.id != t->id) continue;
            int audio = t->audio;
            if (found[audio] || t->seen) break;
            Track *old = fallback[audio];
            /* A scrambled packet hides its PES header too. */
            if (!b.scrambled && (!b.start || !payload(&b))) break;
            if (b.scrambled) {
                t->seen = t->scrambled = locked = 1;
                if (!old || !old->seen) fallback[audio] = t;
                break;
            }
            if (b.pts == MP_NOPTS) break;
            const u8 *p = b.p + b.off;
            if (t->codec == MC_MPEG2 && b.off + 4 <= 188 && be32(p) != 0x1b3) break;
            t->seen = 1;
            if (t->type == 6) {
                if (b.off + 2 > 188 || field(p, 65535) != 0xb77) break;
                t->codec = MC_AC3;
            }
            if (t->codec != MC_OTHER && (t->codec != MC_AAC || mx_known(MC_AAC))) {
                rc = identify(m, t, pos, lim, b);
                if (rc < 0) return rc;
                if (rc) {
                    found[audio] = 1;
                    break;
                }
                if (!audio) t->seen = 0;  /* Try the next sequence header. */
            }
            if (!old || !old->seen || t->codec == MC_AAC) fallback[audio] = t;
            break;
        }
    }
    if (rc < 0) return rc;
    if (locked && !m->nst) {
        m->info.v_codec = m->info.a_codec = MC_OTHER;
        strcpy(m->info.v_name, "MPEG-TS");
        return OS32_ERR_NOSYS;
    }
    for (int i = 0; i < 2; i++) {
        Track *t = fallback[i];
        if (found[i] || !t) continue;
        if (t->scrambled) mx_other(m, !i, MC_OTHER, MW_UNKNOWN, "MPEG-TS");
        else if (t->type == 0x11) mx_other(m, 0, MC_OTHER, MW_UNKNOWN, "AAC LATM");
        else if (t->codec == MC_AAC) mx_other(m, 0, MC_AAC, MW_NOTBUILT, "AAC");
        else if (t->codec == MC_H264) mx_other(m, 1, MC_H264, MW_NOTBUILT, "H.264");
        else if (t->codec == MC_MPEG2) mx_other(m, 1, MC_OTHER, MW_UNKNOWN,
                                                t->type == 1 ? "MPEG-1" : "MPEG-2");
        else {
            static const char hex[] = "0123456789ABCDEF";
            char name[] = {'0','x',hex[t->type >> 4],hex[t->type & 15],0};
            mx_other(m, !i, MC_OTHER, MW_UNKNOWN, name);
        }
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
            if (b.start || q->mw == q->mr) {
                mq_put(q, n, pes_usec(ps, b.pts), 0);
                q->mk[q->mw-1].pos = ps->pos;
            } else {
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
