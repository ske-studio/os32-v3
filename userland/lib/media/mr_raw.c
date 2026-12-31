#include "media_int.h"
#include "minimp3.h"
#include "../../../sys/include/endian_le.h"
#include "../../../sys/include/endian_be.h"
#include <strings.h>

static int first_frame(const u8 *p, u32 n, mp3dec_frame_info_t *f)
{
    mp3dec_t dec;
    mp3dec_init(&dec);
    return mp3dec_decode_frame(&dec, p, n, NULL, f);
}

static int probe(const u8 *p, u32 n, const char *ext)
{
    if (n >= 3 && !memcmp(p, "ID3", 3)) return 90;
    mp3dec_frame_info_t f;
    if (!first_frame(p, n, &f)) return 0;
    if (!f.frame_offset) return 60;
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

static int tagged(const u8 *p, u32 n, int ch, u32 *frames)
{
    unsigned off = 4 + ((p[1] & 8) ? (ch == 2 ? 32 : 17) : (ch == 2 ? 17 : 9));
    unsigned last = off + ((p[1] & 1) ? 0 : 2);
    for (; off <= last && off + 12 <= n; off += 2) {
        if (!memcmp(p + off, "Xing", 4) || !memcmp(p + off, "Info", 4)) {
            if (be32(p + off + 4) & 1) *frames = be32(p + off + 8);
            return 1;
        }
    }
    if (n < 54 || memcmp(p + 36, "VBRI", 4)) return 0;
    *frames = be32(p + 50);
    return 1;
}

static int raw_open(Media *m)
{
    MStream *s = m->st;
    u64 end = m->f.size;
    if (bounds(&m->f, &s->pos, &end)) return OS32_ERR_IO;
    u64 left = end - s->pos;
    u32 n = left < sizeof(m->f.buf) ? left : sizeof(m->f.buf);
    const u8 *p = mio_at(&m->f, s->pos, n);
    if (!p) return OS32_ERR_IO;
    mp3dec_frame_info_t f;
    int samples = first_frame(p, n, &f);
    if (!samples) return OS32_ERR_IO;
    s->pos += f.frame_offset;
    s->codec = MC_MPA;
    s->hz = f.hz;
    s->ch = f.channels;
    m->nst = 1;
    strcpy(m->info.a_name, "MP1");
    m->info.a_name[2] = '0' + f.layer;
    u32 frames = 0, bytes = f.frame_bytes - f.frame_offset;
    if (f.layer == 3 && tagged(p + f.frame_offset, bytes, f.channels, &frames))
        s->pos += bytes;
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

static void raw_close(Media *m) {}

const MReader mr_raw = {.name = "MPEG", .probe = probe, .open = raw_open,
                        .fill = fill, .close = raw_close};
