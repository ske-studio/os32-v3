#include "media_int.h"
#include "../../../sys/include/endian_be.h"
#include <nestegg/nestegg.h>

typedef struct {
    MPull io;
    nestegg *ctx;
    nestegg_packet *pkt;
    unsigned track[2], current, cue, lace;
    u64 limit;
    s64 pts, sync;
    int prefix;
} Mkv;

static int probe(const u8 *p, u32 n, const char *ext)
{
    return n >= 4 && be32(p) == 0x1a45dfa3 ? 90 : 0;
}

static int64_t mkv_read(void *dst, size_t n, void *arg)
{
    Mkv *k = arg;
    MPull *io = &k->io;
    Mio *f = io->f;
    if (io->pos >= k->limit || !n) return 0;
    if (n > k->limit - io->pos) n = k->limit - io->pos;
    const u8 *p = mio_at(f, io->pos, 1);
    if (!p) return -1;
    u32 left = f->base + f->len - io->pos;
    if (n > left) n = left;
    memcpy(dst, p, n);
    io->pos += n;
    return n;
}

static int mkv_seek_io(int64_t off, int whence, void *arg)
{
    Mkv *k = arg;
    return mpull_seek(&k->io, off, whence);
}

static int64_t mkv_tell(void *arg)
{
    return ((Mkv *)arg)->io.pos;
}

static void discard(Mkv *k)
{
    if (k->pkt) nestegg_free_packet(k->pkt);
    k->pkt = NULL;
    k->lace = 0;
}

static void mkv_close(Media *m)
{
    Mkv *k = m->rs;
    if (!k) return;
    discard(k);
    if (k->ctx) nestegg_destroy(k->ctx);
    free(k);
}

static int restart(Mkv *k)
{
    if (nestegg_rewind(k->ctx)) return OS32_ERR_IO;
    discard(k);
    k->sync = 0;
    k->prefix = 1;
    return 0;
}

static int mkv_next(Mkv *k)
{
    uint64_t ns;
    if (k->pkt) return 1;
    int rc = nestegg_read_packet(k->ctx, &k->pkt);
    if (rc != 1) return rc;
    nestegg_packet_track(k->pkt, &k->current);
    nestegg_packet_tstamp(k->pkt, &ns);
    k->pts = ns / 1000;
    return 1;
}

typedef struct {
    unsigned index;
    const char *id;
    MStream s;
} Track;

static Track mkv_track(nestegg *ctx, unsigned i, int video)
{
    static const struct { const char *id; u32 codec; } types[] = {
        {"V_MPEG1", MC_MPEG1}, {"V_MPEG2", MC_MPEG2}, {"V_MPEG4/ISO/AVC", MC_H264},
        {"A_MPEG/L3", MC_MPA}, {"A_MPEG/L2", MC_MPA}, {"A_AC3", MC_AC3},
        {"A_PCM/INT/LIT", MC_PCM}, {"A_PCM/INT/BIG", MC_PCM}
    };
    const char *id = nestegg_track_id_string(ctx, i);
    Track t = {i, id ? id : "?", {.codec = MC_OTHER}};
    if (nestegg_track_packed(ctx, i)) {
        t.id = "MKV-packed";
        return t;
    }
    if (!id || id[0] != (video ? 'V' : 'A')) return t;
    if (!strncmp(id, "A_AAC", 5)) {
        t.s.codec = MC_AAC;
        t.s.cut = 3;
    }
    for (unsigned j = 0; j < sizeof(types)/sizeof(types[0]); j++)
        if (!strcmp(id, types[j].id)) t.s.codec = types[j].codec;
    if (t.s.codec == MC_H264) {
        uint64_t ns;
        t.s.cut = 3;
        if (!nestegg_track_default_duration(ctx, i, &ns) && ns) {
            t.s.period = ns / 1000;
            t.s.fps1000 = 1000000000000ULL / ns;
        }
    }
    if (t.s.codec == MC_PCM) {
        nestegg_audio_params a;
        nestegg_track_audio_params(ctx, i, &a);
        t.s.hz = (u32)a.rate;
        t.s.ch = a.channels;
        t.s.bits = a.depth;
        t.s.be = !strcmp(id, "A_PCM/INT/BIG");
        if (a.depth != 16 && (t.s.be || (a.depth != 8 && a.depth != 24)))
            t.s.codec = MC_OTHER;
    }
    return t;
}

static int mkv_open(Media *m)
{
    Mkv *k = m->rs = calloc(1, sizeof(*k));
    if (!k) return OS32_ERR_NOSPC;
    k->io.f = &m->f;
    k->limit = m->f.size;
    nestegg_io io = {mkv_read, mkv_seek_io, mkv_tell, k};
    if (nestegg_init(&k->ctx, io, NULL, -1)) return OS32_ERR_IO;
    k->prefix = 1;
    uint64_t ns;
    if (!nestegg_duration(k->ctx, &ns)) m->info.dur_ms = ns / 1000000;
    if (m->info.dur_ms) m->info.bitrate = m->f.size * 8000 / m->info.dur_ms;
    unsigned count;
    if (nestegg_track_count(k->ctx, &count)) return OS32_ERR_IO;
    Track pick[2] = {0};
    for (unsigned i = 0; i < count; i++) {
        int j = nestegg_track_type(k->ctx, i);
        if (j != NESTEGG_TRACK_VIDEO && j != NESTEGG_TRACK_AUDIO) continue;
        Track t = mkv_track(k->ctx, i, j == NESTEGG_TRACK_VIDEO);
        if (!pick[j].id || (j && !mx_known(pick[j].s.codec) && mx_known(t.s.codec)))
            pick[j] = t;
    }

    k->cue = pick[0].id ? pick[0].index : pick[1].index;

    /* Inspect the first block of each stream that needs it, then replay from the head. */
    unsigned pending = 0;
    for (int j = 0; j < 2; j++) {
        Track *t = &pick[j];
        MStream *s = &t->s;
        if (!t->id || s->codec == MC_OTHER) continue;
        unsigned char *data;
        size_t n;
        if ((!j || s->codec == MC_AAC) &&
            !nestegg_track_private(k->ctx, t->index, &data, &n) && n) {
            s->extra = data;
            s->extra_len = n;
        }
        if (s->codec == MC_H264) {
            strcpy(m->info.v_name, "H.264");
            if (s->extra_len >= 5) s->nal_len = 1 + (s->extra[4] & 3);
        } else if (s->codec == MC_AAC) strcpy(m->info.a_name, "AAC");
        else if (s->codec == MC_PCM) strcpy(m->info.a_name, "PCM");
        else if (j || mpv_header(m, s, s->extra, s->extra_len)) pending |= 1u << j;
    }
    int scanned = pending != 0;
    /* Bound even a single long packet or a gap without blocks. */
    if (k->limit - k->io.pos > (16u << 20)) k->limit = k->io.pos + (16u << 20);
    while (pending && mkv_next(k) == 1) {
        for (int j = 0; j < 2; j++) {
            Track *t = &pick[j];
            if (!(pending & (1u << j)) || k->current != t->index) continue;
            unsigned char *p;
            size_t n;
            if (nestegg_packet_data(k->pkt, 0, &p, &n) ||
                (j ? !mx_audio_head(m, &t->s, p, n, t->s.codec) : mpv_header(m, &t->s, p, n)))
                t->s.codec = MC_OTHER;
            pending &= ~(1u << j);
        }
        discard(k);
    }
    k->limit = m->f.size;
    for (int j = 0; j < 2; j++) {
        Track *t = &pick[j];
        if (!t->id) continue;
        if (t->s.codec == MC_OTHER || (pending & (1u << j))) {
            const char *id = t->id;
            if (*id && id[1] == '_') id += 2;
            if (!strcmp(id, "MPEGH/ISO/HEVC")) id = "HEVC";
            char name[12] = {0};
            strncpy(name, id, 11);
            mx_other(m, !j, MC_OTHER, MW_UNKNOWN, name);
        } else {
            if (t->s.extra_len) {
                u8 *copy = malloc(t->s.extra_len);
                if (!copy) return OS32_ERR_NOSPC;
                memcpy(copy, t->s.extra, t->s.extra_len);
                t->s.extra = copy;
            }
            k->track[m->nst] = t->index;
            m->st[m->nst++] = t->s;
        }
    }
    return scanned ? restart(k) : 0;
}

static int key(Mkv *k)
{
    return nestegg_packet_has_keyframe(k->pkt) != NESTEGG_PACKET_HAS_KEYFRAME_FALSE;
}

static void audio_start(Media *m, Mkv *k)
{
    if (k->sync != MP_NOPTS) {
        mx_audio_at(m, k->pts);
        k->sync = MP_NOPTS;
    }
}

static int mkv_fill(Media *m, int want)
{
    Mkv *k = m->rs;
    int rc = mkv_next(k);
    if (rc != 1) return rc == 0 ? 2 : OS32_ERR_IO;
    int i = 0;
    while (i < (int)m->nst && k->track[i] != k->current) i++;
    if (i == (int)m->nst || !m->st[i].used || (i == m->ai && k->pts < k->sync)) {
        discard(k);
        return 1;
    }
    MStream *s = &m->st[i];
    u32 prefix = s->cut == 1 && k->prefix ? s->extra_len : 0;
    unsigned count;
    nestegg_packet_count(k->pkt, &count);
    size_t n, total = prefix;
    unsigned char *p;
    if (s->cut == 3) {
        for (; k->lace < count; k->lace++) {
            nestegg_packet_data(k->pkt, k->lace, &p, &n);
            if (!n) continue;
            u8 *dst = mq_room(&s->q, n);
            if (!dst) {
                m->full = i;
                return 0;
            }
            if (!k->lace && i == m->ai) audio_start(m, k);
            memcpy(dst, p, n);
            mq_put(&s->q, n, k->lace ? MP_NOPTS : k->pts, key(k));
        }
        discard(k);
        return 1;
    }
    for (unsigned j = 0; j < count; j++) {
        nestegg_packet_data(k->pkt, j, &p, &n);
        total += n;
    }
    u8 *dst = mq_room(&s->q, total);
    if (!dst) {
        m->full = i;
        return 0;
    }
    if (prefix) memcpy(dst, s->extra, prefix);
    dst += prefix;
    for (unsigned j = 0; j < count; j++) {
        nestegg_packet_data(k->pkt, j, &p, &n);
        memcpy(dst, p, n);
        dst += n;
    }
    if (i == m->vi) k->prefix = 0;
    if (i == m->ai) audio_start(m, k);
    mq_put(&s->q, total, k->pts, key(k));
    discard(k);
    return 1;
}

static int mkv_seek(Media *m, s64 us, int back, s64 *got)
{
    Mkv *k = m->rs;
    *got = 0;
    if (!us) return restart(k);
    unsigned track = k->track[m->vi >= 0 ? m->vi : m->ai];
    for (int retry = 0; retry < 2; retry++) {
        if (nestegg_track_seek(k->ctx, k->cue, us * 1000)) return OS32_ERR_NOSYS;
        discard(k);
        while (mkv_next(k) == 1) {
            if (k->current == track && key(k) && (back || retry || k->pts >= us)) {
                if (back && k->pts >= m->now) return restart(k);
                if (retry && k->pts <= m->now) break;
                k->prefix = 1;
                *got = k->sync = k->pts;
                return 0;
            }
            discard(k);
        }
        if (back) return restart(k);
    }
    *got = us;
    return 1;
}

const MReader mr_mkv = {"MKV", probe, mkv_open, mkv_fill, mkv_seek, mkv_close};
