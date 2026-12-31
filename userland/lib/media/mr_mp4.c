#include "media_int.h"
#include "../../../sys/include/endian_be.h"

#define TAG(s) ((u32)(s)[0]<<24 | (u32)(s)[1]<<16 | (u32)(s)[2]<<8 | (s)[3])
typedef struct { u64 at, end; u32 type, header; } Box;
typedef struct { Box sz, offsets, map, time, keys, extra; u32 type, codec, scale, ch, bits, hz; } Track;
typedef struct { u64 off; u32 chunk, left, sample, run; } Mp4Cur;
typedef struct {
    unsigned int *size, *map, *offset, *time, *key;
    u32 count, fixed, chunks, runs, wide, pcm;
    Mp4Cur cur;
} Table;
typedef struct { Table table[2]; } Mp4;

static int probe(const u8 *p, u32 n, const char *ext)
{
    if (n < 8) return 0;
    u32 type = be32(p + 4);
    if (type == TAG("ftyp")) return 90;
    if (be32(p) != 1 && be32(p) < 8) return 0;
    return type == TAG("moov") || type == TAG("mdat") || type == TAG("wide") ||
           type == TAG("free") || type == TAG("skip") || type == TAG("pnot") ? 80 : 0;
}

static u64 be64(const u8 *p)
{
    return (u64)be32(p) << 32 | be32(p + 4);
}

static const u8 *head(Mio *f, Box b, u32 n)
{
    return b.at <= b.end && n <= b.end - b.at ? mio_at(f, b.at, n) : NULL;
}

/* Advance the parent past one child, retaining only file positions across reads. */
static Box mp4_box(Mio *f, Box *parent)
{
    const u8 *p = head(f, *parent, 8);
    if (!p) return (Box){0};
    u64 size = be32(p), start = parent->at;
    u32 type = be32(p + 4), len = 8;
    if (size == 1) {
        len = 16;
        p = head(f, *parent, len);
        if (!p) return (Box){0};
        size = be64(p + 8);
    } else if (!size) size = f->size - start;
    if (size < len || size > parent->end - start) return (Box){0};
    parent->at += size;
    return (Box){start + len, parent->at, type, len};
}

static Box child(Mio *f, Box parent, u32 type)
{
    for (;;) {
        Box b = mp4_box(f, &parent);
        if (!b.type || b.type == type) return b;
    }
}

static u32 clock_scale(Mio *f, Box b, u64 *duration)
{
    const u8 *p = head(f, b, 20);
    if (!p || *p > 1) return 0;
    if (*p) {
        p = head(f, b, 32);
        if (!p) return 0;
        if (duration) *duration = be64(p + 24);
        return be32(p + 20);
    }
    if (duration) *duration = be32(p + 16);
    return be32(p + 12);
}

/* MPEG-4 descriptor sizes use up to four groups of seven bits. */
static int descriptor(Mio *f, Box *b, u8 tag)
{
    const u8 *p = head(f, *b, 2);
    if (!p || *p != tag) return 0;
    u32 n = 0;
    for (u32 i = 1; i <= 4; i++) {
        p = head(f, *b, i + 1);
        if (!p) return 0;
        n = (n << 7) | (p[i] & 127);
        if (!(p[i] & 128)) {
            b->at += i + 1;
            if (n > b->end - b->at) return 0;
            b->end = b->at + n;
            return 1;
        }
    }
    return 0;
}

static u32 audio_type(Mio *f, Box entry, Track *t)
{
    u32 type = t->type;
    if (type == TAG("ac-3")) return MC_AC3;
    if (type == TAG(".mp3") || type == TAG(".mp2") || type == TAG("ms\0U")) return MC_MPA;
    const u8 *p = head(f, entry, 28);
    if (!p) return MC_OTHER;
    u32 version = be32(p + 8) >> 16;
    t->ch = be32(p + 16) >> 16;
    t->bits = be32(p + 16) & 65535;
    t->hz = be32(p + 24) >> 16;
    if ((type == TAG("sowt") || type == TAG("twos")) && t->bits == 16)
        return MC_PCM;
    if (type == TAG("raw ") && t->bits == 8) return MC_PCM;
    if (type != TAG("mp4a")) return MC_OTHER;
    entry.at += version == 2 ? 64 : version == 1 ? 44 : 28;
    Box wave = child(f, entry, TAG("wave"));
    Box b = child(f, wave.type ? wave : entry, TAG("esds"));
    b.at += 4;
    if (!descriptor(f, &b, 3) || !(p = head(f, b, 3))) return MC_OTHER;
    u8 flags = p[2];
    b.at += 3 + ((flags & 128) ? 2 : 0);
    if (flags & 64) {
        p = head(f, b, 1);
        if (!p) return MC_OTHER;
        b.at += 1 + *p;
    }
    if (flags & 32) b.at += 2;
    if (!descriptor(f, &b, 4) || !(p = head(f, b, 13))) return MC_OTHER;
    u32 object = *p;
    if (object == 0x6b || object == 0x69) return MC_MPA;
    if (object == 0xa5) return MC_AC3;
    if (object != 0x40 && (object < 0x66 || object > 0x68)) return MC_OTHER;
    b.at += 13;
    if (descriptor(f, &b, 5)) t->extra = b;
    return MC_AAC;
}

static int mp4_track(Mio *f, Box trak, Track *selected)
{
    Box mdia = child(f, trak, TAG("mdia"));
    const u8 *p = head(f, child(f, mdia, TAG("hdlr")), 12);
    if (!p) return OS32_ERR_IO;
    u32 handler = be32(p + 8);
    int audio = handler == TAG("soun");
    if (!audio && handler != TAG("vide")) return 0;
    Track *slot = &selected[audio];
    if (slot->type && (!audio || mx_known(slot->codec))) return 0;
    Track t = {0};
    t.scale = clock_scale(f, child(f, mdia, TAG("mdhd")), NULL);
    Box st = child(f, child(f, mdia, TAG("minf")), TAG("stbl"));
    Box sd = {0};
    while (st.at < st.end) {
        Box b = mp4_box(f, &st);
        if (!b.type) return OS32_ERR_IO;
        if (b.type == TAG("stsd")) sd = b;
        else if (b.type == TAG("stsz")) t.sz = b;
        else if (b.type == TAG("stco") || b.type == TAG("co64")) t.offsets = b;
        else if (b.type == TAG("stsc")) t.map = b;
        else if (b.type == TAG("stts")) t.time = b;
        else if (b.type == TAG("stss")) t.keys = b;
    }
    /* An empty track can also have an empty sample description. */
    if (t.sz.end - t.sz.at == 12) {
        p = head(f, t.sz, 12);
        if (p && !be32(p + 8)) return 0;
    }
    p = head(f, sd, 8);
    if (!t.scale || !p || !be32(p + 4)) return OS32_ERR_IO;
    sd.at += 8;
    Box entry = mp4_box(f, &sd);
    if (!entry.type) return OS32_ERR_IO;
    t.type = entry.type;
    if (audio) t.codec = audio_type(f, entry, &t);
    else if (t.type == TAG("avc1") || t.type == TAG("avc3")) {
        t.codec = MC_H264;
        entry.at += 78;
        t.extra = child(f, entry, TAG("avcC"));
    }
    if (!slot->type || mx_known(t.codec)) *slot = t;
    return 0;
}

static int words(Mio *f, Box b, unsigned int **out, u32 width, u32 *count)
{
    const u8 *p = head(f, b, 8);
    if (!p) return OS32_ERR_IO;
    u32 n = be32(p + 4);
    b.at += 8;
    if (!n || (u64)n * width * 4 != b.end - b.at) return OS32_ERR_IO;
    if (count) *count = n;
    unsigned int *data = malloc(n * width * 4);
    if (!data) return OS32_ERR_NOSPC;
    *out = data;
    if (mio_copy(f, b.at, data, n * width * 4)) return OS32_ERR_IO;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    for (u32 i = 0; i < n * width; i++) data[i] = __builtin_bswap32(data[i]);
#endif
    return 0;
}

static void chunk(Table *t, Mp4Cur *c)
{
    if (c->run + 1 < t->runs && t->map[3*c->run + 3] == c->chunk + 1) c->run++;
    c->left = t->map[3*c->run + 1];
    unsigned int *p = t->offset + c->chunk * (1 + t->wide);
    c->off = t->wide ? (u64)p[0] << 32 | p[1] : p[0];
}

static u32 mp4_step(Table *t, Mp4Cur *c, u64 room)
{
    u32 count = 1;
    if (t->pcm) {
        u32 frames = room / t->fixed;
        if (frames) count = frames < c->left ? frames : c->left;
    }
    u32 n = t->fixed ? t->fixed * count : t->size[c->sample];
    c->off += n;
    c->sample += count;
    c->left -= count;
    if (!c->left && ++c->chunk < t->chunks) chunk(t, c);
    return n;
}

static void rewind_table(Table *t)
{
    t->cur = (Mp4Cur){0};
    chunk(t, &t->cur);
    while (t->size && t->cur.sample < t->count && !t->size[t->cur.sample])
        mp4_step(t, &t->cur, 0);
}

static int mp4_table(Mio *f, Track *track, Table *t, int video)
{
    Box sz = track->sz, offsets = track->offsets, keys = track->keys;
    const u8 *p = head(f, sz, 12);
    if (!p) return OS32_ERR_IO;
    t->fixed = be32(p + 4);
    t->count = be32(p + 8);
    if (sz.end - sz.at != 12 + (t->fixed ? 0 : 4ULL * t->count))
        return OS32_ERR_IO;
    int rc;
    if (track->codec == MC_PCM) {
        if (!track->ch || !track->hz) return OS32_ERR_IO;
        t->fixed = track->ch * track->bits / 8;
        t->pcm = 1;
    } else if (!t->fixed) {
        sz.at += 4;
        rc = words(f, sz, &t->size, 1, NULL);
        if (rc) return rc;
    }
    t->wide = offsets.type == TAG("co64");
    rc = words(f, offsets, &t->offset, 1 + t->wide, &t->chunks);
    if (rc) return rc;
    rc = words(f, track->map, &t->map, 3, &t->runs);
    if (rc) return rc;
    if (t->map[0] != 1) return OS32_ERR_IO;
    u64 total = 0;
    for (u32 i = 0; i < t->runs; i++) {
        unsigned int *r = t->map + 3*i;
        u32 end = i + 1 < t->runs ? r[3] : t->chunks + 1;
        if (!r[1] || !r[2] || r[0] >= end || end > t->chunks + 1) return OS32_ERR_IO;
        total += (u64)(end - r[0]) * r[1];
    }
    if (total != t->count) return OS32_ERR_IO;
    u32 n;
    rc = words(f, track->time, &t->time, 2, &n);
    if (rc) return rc;
    total = 0;
    for (u32 i = 0; i < n; i++) {
        if (!t->time[2*i]) return OS32_ERR_IO;
        total += t->time[2*i];
    }
    if (total != t->count) return OS32_ERR_IO;
    rewind_table(t);
    return video && keys.type ? words(f, keys, &t->key, 1, NULL) : 0;
}

static void release(Table *t)
{
    free(t->size);
    free(t->map);
    free(t->offset);
    free(t->time);
    free(t->key);
    *t = (Table){0};
}

static void mp4_close(Media *m)
{
    Mp4 *mp = m->rs;
    if (!mp) return;
    release(&mp->table[0]);
    release(&mp->table[1]);
    free(mp);
}

static int add_track(Media *m, Track *track, int video)
{
    Mp4 *mp = m->rs;
    Table *t = &mp->table[m->nst];
    MStream s = {.codec = track->codec};
    /* MPEG video is identified from the first nonempty sample. */
    if (s.codec == MC_NONE || mx_known(s.codec)) {
        int rc = mp4_table(&m->f, track, t, video);
        if (rc) return rc;
        if (t->cur.sample == t->count || t->cur.off >= m->f.size) {
            release(t);
            return 0;
        }
    }
    if (s.codec == MC_H264 || s.codec == MC_AAC) {
        Box b = track->extra;
        if (b.end > b.at) {
            s.extra_len = b.end - b.at;
            u8 *data = malloc(s.extra_len);
            if (!data) return OS32_ERR_NOSPC;
            if (mio_copy(&m->f, b.at, data, s.extra_len)) {
                free(data);
                return OS32_ERR_IO;
            }
            s.extra = data;
            if (video && s.extra_len >= 5) s.nal_len = 1 + (data[4] & 3);
        }
        if (video) strcpy(m->info.v_name, "H.264");
        else strcpy(m->info.a_name, "AAC");
    } else if (s.codec == MC_PCM) {
        s.bits = track->bits;
        s.ch = track->ch;
        s.hz = track->hz;
        s.be = track->type == TAG("twos");
        strcpy(m->info.a_name, "PCM");
    } else if (t->count) {
        u32 n = t->fixed ? t->fixed : t->size[t->cur.sample];
        u32 limit = video ? 160 : 4096;
        if (n > limit) n = limit;
        const u8 *p = mio_at(&m->f, t->cur.off, n);
        if (!p) return OS32_ERR_IO;
        if (video ? mpv_header(m, &s, p, n) : !mx_audio_head(m, &s, p, n, s.codec))
            s.codec = MC_OTHER;
    }
    if (s.codec == MC_OTHER) {
        u32 id = track->type;
        char name[] = {id >> 24, id >> 16, id >> 8, id, 0};
        for (int i = 0; i < 4; i++)
            if (name[i] < 0x20 || name[i] > 0x7e) name[i] = '?';
        mx_other(m, video, MC_OTHER, MW_UNKNOWN, name);
        release(t);
        return 0;
    }
    if (video) m->info.frames = t->count;
    m->st[m->nst++] = s;
    return 0;
}

static int mp4_open(Media *m)
{
    Mio *f = &m->f;
    Box moov = child(f, (Box){0, f->size}, TAG("moov"));
    if (!moov.type) return OS32_ERR_IO;
    if (moov.end - moov.at + moov.header > MX_MOOV_MAX) return OS32_ERR_NOSPC;
    if (child(f, moov, TAG("mvex")).type) {
        m->info.v_codec = m->info.a_codec = MC_OTHER;
        strcpy(m->info.v_name, "fMP4");
        return OS32_ERR_NOSYS;
    }
    u64 duration;
    u32 scale = clock_scale(f, child(f, moov, TAG("mvhd")), &duration);
    if (!scale) return OS32_ERR_IO;
    if (duration != 0xffffffff && duration != ~(u64)0)
        m->info.dur_ms = mx_us(duration, scale) / 1000;
    if (m->info.dur_ms) m->info.bitrate = f->size * 8000 / m->info.dur_ms;
    Track selected[2] = {0};
    while (moov.at < moov.end) {
        Box b = mp4_box(f, &moov);
        if (!b.type || b.type == TAG("cmov")) return OS32_ERR_IO;
        if (b.type == TAG("trak") && mp4_track(f, b, selected)) return OS32_ERR_IO;
    }
    m->rs = calloc(1, sizeof(Mp4));
    if (!m->rs) return OS32_ERR_NOSPC;
    for (int i = 0; i < 2; i++) {
        if (!selected[i].type) continue;
        int rc = add_track(m, selected + i, !i);
        if (rc) return rc;
    }
    return 0;
}

static int mp4_fill(Media *m, int want)
{
    Mp4 *mp = m->rs;
    Mio *f = &m->f;
    u64 start = mp->table[want].cur.off;
    int pushed = 0, skip = -1;
    if (start >= f->size) mq_finish(&m->st[want].q);
    else {
        /* Start at a peer slightly behind, so interleaved chunks are read once. */
        u64 at = start;
        for (int j = 0; j < (int)m->nst; j++) {
            MStream *s = &m->st[j];
            u64 pos = mp->table[j].cur.off;
            if (s->used && !s->q.eof && s->q.cap < MEDIA_QMAX && pos < at &&
                start - pos <= 512 * 1024) at = pos;
        }
        if (!mio_at(f, at, 1)) return OS32_ERR_IO;
    }
    u64 end = f->base + f->len;
    for (;;) {
        int i = -1, active = 0;
        u64 off = end;
        for (int j = 0; j < (int)m->nst; j++) {
            MStream *s = &m->st[j];
            if (!s->used || s->q.eof) continue;
            active = 1;
            u64 pos = mp->table[j].cur.off;
            if (j != skip && pos >= f->base && pos < off) {
                i = j;
                off = pos;
            }
        }
        if (i < 0) return active ? 1 : 2;
        Table *t = &mp->table[i];
        Mp4Cur next = t->cur;
        u32 n = 0;
        do {
            Mp4Cur after = next;
            u32 len = mp4_step(t, &after, end - next.off);
            if (n && len > f->size - next.off) break;
            next = after;
            n += len;
        } while (next.sample < t->count && next.off == off + n && next.off < end &&
                 (!t->pcm || end - next.off >= t->fixed));
        int rc = n ? mx_push(m, i, off, n, MP_NOPTS, 0) : 1;
        if (rc < 0) return rc;
        if (!rc) {
            if (i != want && m->st[i].q.cap >= MEDIA_QMAX) {
                skip = i;
                continue;
            }
            m->full = i;
            return pushed;
        }
        if (rc == 2 || next.sample == t->count) mq_finish(&m->st[i].q);
        t->cur = next;
        pushed = 1;
        if (off + n > end) end = f->base;
    }
}

static int mp4_seek(Media *m, s64 us, int back, s64 *got)
{
    if (us) return OS32_ERR_NOSYS;
    Mp4 *mp = m->rs;
    for (u32 i = 0; i < m->nst; i++) {
        if (!m->st[i].used) continue;
        rewind_table(&mp->table[i]);
    }
    *got = 0;
    return 0;
}

const MReader mr_mp4 = {"MP4", probe, mp4_open, mp4_fill, mp4_seek, mp4_close};
