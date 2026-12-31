#include "media_int.h"
#include "../../../sys/include/endian_le.h"

#define TAG(s) ((u32)(s)[0] | (u32)(s)[1]<<8 | (u32)(s)[2]<<16 | (u32)(s)[3]<<24)
typedef struct { u64 data, next; u32 id, n; } Chunk;
typedef struct {
    u32 id, scale, rate, length, sample, codec, hz, ch, bits, tag;
    u64 extra;
    u32 len;
    char name[5];
} Track;
typedef struct { u32 frame, off, audio; } Key;
typedef struct {
    Track v, a;
    u64 start, pos, tail, base;
    u32 audio, count, cap;
    Key *keys;
    int audio_only;
    s64 sync;
} Avi;

static int probe(const u8 *p, u32 n, const char *ext)
{
    return n >= 12 && le32_rd(p) == TAG("RIFF") && le32_rd(p+8) == TAG("AVI ") ? 90 : 0;
}

/* LIST and RIFF expose their type and the range inside it. */
static int avi_chunk(Mio *f, u64 pos, u64 end, Chunk *c)
{
    if (pos + 8 > end) return 0;
    const u8 *p = mio_at(f, pos, 8);
    if (!p) return 0;
    c->id = le32_rd(p);
    c->n = le32_rd(p+4);
    c->data = pos + 8;
    c->next = c->data + c->n + (c->n & 1);
    if (c->data + c->n > end) c->n = end - c->data;
    if (c->id == TAG("LIST") || c->id == TAG("RIFF")) {
        if (c->n < 4) {
            c->next = end;
            c->n = end - c->data;
        }
        if (end - c->data < 4 || !(p = mio_at(f, c->data, 4))) return 0;
        c->id = le32_rd(p);
        c->data += 4;
        c->n -= 4;
    }
    return 1;
}

static void stream(Mio *f, Avi *a, Chunk list, u32 num)
{
    Track t = {0};
    Chunk c;
    u32 type = 0;
    for (u64 pos = list.data; avi_chunk(f, pos, list.data + list.n, &c); pos = c.next) {
        const u8 *p;
        if (c.id == TAG("strh") && c.n >= 48 && (p = mio_at(f, c.data, 48))) {
            type = le32_rd(p);
            __builtin_memcpy(t.name, p+4, 4);
            t.id = ('0' + num/10) | (('0' + num%10) << 8);
            t.scale = le32_rd(p+20);
            t.rate = le32_rd(p+24);
            t.length = le32_rd(p+32);
            t.sample = le32_rd(p+44);
        }
        if (c.id != TAG("strf") || !type) continue;
        if (type == TAG("vids") && !a->v.id) {
            if (c.n >= 20 && (p = mio_at(f, c.data, 20)) && le32_rd(p+16))
                __builtin_memcpy(t.name, p+16, 4);
            for (int i = 0; i < 4; i++)
                if (t.name[i] < 0x20 || t.name[i] > 0x7e) t.name[i] = '?';
            a->v = t;
        } else if (type == TAG("auds") && c.n >= 16 && (p = mio_at(f, c.data, 16))) {
            t.tag = le16_rd(p);
            t.ch = le16_rd(p+2);
            t.hz = le32_rd(p+4);
            t.bits = le16_rd(p+14);
            if (t.tag == 1 && t.hz && (t.ch == 1 || t.ch == 2) &&
                (t.bits == 8 || t.bits == 16 || t.bits == 24)) t.codec = MC_PCM;
            if (t.tag == 0x50 || t.tag == 0x55) t.codec = MC_MPA;
            if (t.tag == 0x2000) t.codec = MC_AC3;
            if (t.tag == 0xff || t.tag == 0x706d) {
                t.codec = MC_AAC;
                if (c.n >= 20 && mx_known(MC_AAC) && (p = mio_at(f, c.data, 18))) {
                    t.extra = c.data + 18;
                    t.len = le16_rd(p+16);
                    if (t.len > c.n - 18) t.len = 0;
                }
            }
            if (!a->a.id || (!mx_known(a->a.codec) && mx_known(t.codec))) a->a = t;
        }
    }
}

static int avi_headers(Mio *f, Avi *a)
{
    Chunk c;
    u32 num = 0;
    for (u64 pos = 12; avi_chunk(f, pos, f->size, &c); pos = c.next) {
        if (c.id == TAG("hdrl")) {
            Chunk s;
            for (u64 j = c.data; avi_chunk(f, j, c.data+c.n, &s); j = s.next)
                if (s.id == TAG("strl")) stream(f, a, s, num++);
        } else if (c.id == TAG("movi")) {
            a->start = a->pos = c.data;
            a->tail = c.next;
            return 1;
        }
    }
    return 0;
}

static int video(Avi *a, u32 id)
{
    return (id & 0xffff) == a->v.id && (id >> 16 == TAG("00dc") >> 16 ||
                                       id >> 16 == TAG("00db") >> 16);
}

static int audio(Avi *a, u32 id)
{
    return (id & 0xffff) == a->a.id && id >> 16 == TAG("00wb") >> 16;
}

static s64 time_us(Track *t, u32 units)
{
    return t->rate ? mx_us((u64)units * t->scale, t->rate) : 0;
}

static s64 sound_time(Avi *a, u32 amount)
{
    return time_us(&a->a, a->a.sample ? amount / a->a.sample : amount);
}

static int next_chunk(Mio *f, u64 pos, u64 end, Chunk *c)
{
    if (!avi_chunk(f, pos, end, c)) return 0;
    if (c->id == TAG("rec ") || c->id == TAG("movi") || c->id == TAG("AVIX"))
        c->next = c->data;
    return 1;
}

static int avi_open(Media *m)
{
    Avi *a = m->rs = calloc(1, sizeof(*a));
    if (!a) return OS32_ERR_NOSPC;
    if (!avi_headers(&m->f, a)) return OS32_ERR_IO;
    a->sync = MP_NOPTS;
    Track *t = &a->a, *d = a->v.id ? &a->v : t;
    m->info.dur_ms = time_us(d, d->length) / 1000;
    if (m->info.dur_ms) m->info.bitrate = m->f.size * 8000 / m->info.dur_ms;
    int v = !!a->v.id, sound = t->codec == MC_MPA || t->codec == MC_AC3;
    if (t->codec == MC_AAC && t->len >= 2) sound = 1;
    Chunk c;
    u64 end = a->start + (16u << 20);
    if (end > m->f.size) end = m->f.size;
    for (u64 pos = a->start; (v || sound) && next_chunk(&m->f, pos, end, &c); pos = c.next) {
        if (!c.n || !((v && video(a, c.id)) || (sound && audio(a, c.id)))) continue;
        u32 n = c.n < 4096 ? c.n : 4096;
        const u8 *p = mio_at(&m->f, c.data, n);
        if (!p) return OS32_ERR_IO;
        MStream s = {0};
        if (video(a, c.id)) {
            v = 0;
            if (!mpv_header(m, &s, p, n)) m->st[m->nst++] = s;
            else mx_other(m, 1, MC_OTHER, MW_UNKNOWN, a->v.name);
        } else {
            sound = 0;
            if (t->codec == MC_AAC) {
                Adts h;
                if (adts_header(p, n, &h)) t->len = 0;
            } else if (mx_audio_head(m, &s, p, n, t->codec)) m->st[m->nst++] = s;
            else t->codec = 0;
        }
    }
    if (v) mx_other(m, 1, MC_OTHER, MW_UNKNOWN, a->v.name);
    if (t->codec == MC_PCM || t->codec == MC_AAC) {
        MStream *s = &m->st[m->nst++];
        s->codec = t->codec;
        s->hz = t->hz;
        s->ch = t->ch;
        s->bits = t->bits;
        strcpy(m->info.a_name, t->codec == MC_PCM ? "PCM" : "AAC");
        if (t->len >= 2 && !sound) {
            s->cut = 3;
            void *extra = malloc(t->len);
            if (!extra) return OS32_ERR_NOSPC;
            s->extra = extra;
            s->extra_len = t->len;
            return mio_copy(&m->f, t->extra, extra, t->len);
        }
    } else if (t->id && (!t->codec || sound)) {
        const char *name = t->tag == 2 ? "MS ADPCM" : t->tag == 17 ? "IMA ADPCM" :
            t->tag == 0x2001 ? "DTS" : t->tag == 0xfffe ? "EXTENSIBLE" : "OTHER";
        mx_other(m, 0, MC_OTHER, MW_UNKNOWN, name);
    }
    return 0;
}

static int avi_fill(Media *m, int want)
{
    Avi *a = m->rs;
    Chunk c;
    if (!next_chunk(&m->f, a->pos, m->f.size, &c)) return 2;
    int i = video(a, c.id) ? m->vi : audio(a, c.id) ? m->ai : -1;
    if (i >= 0 && c.n && !m->st[i].q.eof) {
        int sync = i == m->ai && a->sync != MP_NOPTS;
        s64 t = sync ? sound_time(a, a->audio) : 0;
        if (!sync || t >= a->sync) {
            int rc = mx_push(m, i, c.data, c.n, MP_NOPTS, 0);
            if (!rc) m->full = i;
            if (rc != 1) return rc;
            if (sync) {
                mx_audio_at(m, t);
                a->sync = MP_NOPTS;
            }
        }
        if (i == m->ai) a->audio += a->a.sample ? c.n : 1;
    }
    a->pos = c.next;
    return 1;
}

static int add_key(Avi *a, Key key)
{
    if (a->count == a->cap) {
        u32 cap = a->cap ? a->cap * 2 : 256;
        Key *p = realloc(a->keys, cap * sizeof(Key));
        if (!p) return 0;
        a->keys = p;
        a->cap = cap;
    }
    a->keys[a->count++] = key;
    return 1;
}

static int avi_index(Media *m)
{
    Avi *a = m->rs;
    Mio *f = &m->f;
    Chunk c;
    u64 pos = a->tail;
    for (;;) {
        if (!avi_chunk(f, pos, f->size, &c)) return 0;
        if (c.id == TAG("idx1")) break;
        if (c.id == TAG("AVIX")) return 0;
        pos = c.next;
    }
    if (c.next > f->size || c.n < 16 || c.n % 16) return 0;
    u32 id = 0, off = 0;
    u32 frame = 0, amount = 0;
    s64 next = 0;
    a->audio_only = m->vi < 0;
    a->count = 0;
    for (pos = c.data; pos < c.next;) {
        u32 n = c.next - pos;
        if (n > sizeof(f->buf)) n = sizeof(f->buf);
        const u8 *p = mio_at(f, pos, n);
        if (!p) return 0;
        for (u32 j = 0; j < n; j += 16) {
            u32 tag = le32_rd(p+j);
            u32 size = le32_rd(p+j+12);
            Key k = {frame, le32_rd(p+j+8), amount};
            if (!id && (video(a, tag) || audio(a, tag))) {
                id = tag;
                off = k.off;
            }
            if (video(a, tag)) {
                if (m->vi >= 0 && size && (le32_rd(p+j+4) & 16) && !add_key(a, k))
                    return 0;
                frame++;
            } else if (audio(a, tag) && size) {
                if (a->audio_only && sound_time(a, amount) >= next) {
                    if (!add_key(a, k)) return 0;
                    next = sound_time(a, amount) + 1000000;
                }
                amount += a->a.sample ? size : 1;
            }
        }
        pos += n;
    }
    if (!a->count) return 0;

    /* Only leave the index window after collecting all needed entries. */
    a->base = a->start - 4;
    const u8 *first = mio_at(f, a->base + off, 4);
    if (first && le32_rd(first) == id) return 1;
    a->base = 0;
    first = mio_at(f, off, 4);
    return first && le32_rd(first) == id;
}

static s64 key_time(Avi *a, Key k)
{
    return a->audio_only ? sound_time(a, k.audio) : time_us(&a->v, k.frame);
}

static int avi_seek(Media *m, s64 us, int back, s64 *got)
{
    Avi *a = m->rs;
    *got = 0;
    Key k = {0};
    if (us) {
        Track *t = m->vi >= 0 ? &a->v : &a->a;
        if (!t->rate || !t->scale) return OS32_ERR_NOSYS;
        if ((!a->count || a->audio_only != (m->vi < 0)) && !avi_index(m)) {
            a->count = 0;
            return OS32_ERR_NOSYS;
        }
        u32 lo = 0, hi = a->count;
        while (lo < hi) {
            u32 mid = (lo + hi) / 2;
            s64 time = key_time(a, a->keys[mid]);
            if (time < us || (back && time == us)) lo = mid + 1;
            else hi = mid;
        }
        if (back && lo) k = a->keys[lo-1];
        if (!back) k = a->keys[lo == a->count ? lo-1 : lo];
        *got = key_time(a, k);
        if (!back && *got < us && *got <= m->now) {
            *got = us;
            return 1;
        }
    }
    a->pos = k.off ? a->base + k.off : a->start;
    a->audio = k.audio;
    a->sync = *got;
    return 0;
}

static void avi_close(Media *m)
{
    Avi *a = m->rs;
    if (a) free(a->keys);
    free(a);
}

const MReader mr_avi = {"AVI", probe, avi_open, avi_fill, avi_seek, avi_close};
