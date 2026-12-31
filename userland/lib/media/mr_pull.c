#include "media_int.h"
#include <strings.h>

static int probe(const u8 *p, u32 n, const char *ext)
{
    if (n >= 4 && (!memcmp(p, "fLaC", 4) || !memcmp(p, "OggS", 4))) return 100;
    if (n < 10 || memcmp(p, "ID3", 3)) return 0;
    u32 size = (p[6] << 21) | (p[7] << 14) | (p[8] << 7) | p[9];
    size += (p[5] & 16) ? 20 : 10;
    if (size + 4 <= n) return !memcmp(p + size, "fLaC", 4) ? 100 : 0;
    return size + 4 > 4096 && !strcasecmp(ext, ".flac") ? 95 : 0;
}

static const char *ogg_codec(const u8 *p, u32 n)
{
    static const struct { const char *tag, *name; } tags[] = {
        {"\001vorbis", "Vorbis"}, {"OpusHead", "Opus"}, {"\177FLAC", "FLAC"},
        {"Speex   ", "Speex"}, {"\200theora", "Theora"}
    };
    const char *first = NULL;
    for (int page = 0; page < 8 && n >= 27; page++) {
        if (memcmp(p, "OggS", 4) || !(p[5] & 2)) break;
        u32 head = 27 + p[26], len = 0;
        if (head > n) break;
        for (u32 i = 27; i < head; i++) len += p[i];
        for (u32 i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) {
            u32 k = strlen(tags[i].tag);
            if (k <= len && k <= n - head && !memcmp(p + head, tags[i].tag, k)) {
                if (!i) return tags[i].name;
                if (!first) first = tags[i].name;
                break;
            }
        }
        if (head + len > n) break;
        p += head + len;
        n -= head + len;
    }
    return first ? first : "Ogg";
}

static int pull_open(Media *m)
{
    u32 n = m->f.size < 4096 ? m->f.size : 4096;
    const u8 *p = mio_at(&m->f, 0, n);
    if (!p) return OS32_ERR_IO;
    MStream *s = m->st;
    m->nst = s->pull = 1;
    if (!memcmp(p, "OggS", 4)) {
        const char *name = ogg_codec(p, n);
        strcpy(m->info.container, "Ogg");
        strcpy(m->info.a_name, name);
        s->codec = !strcmp(name, "Vorbis") ? MC_VORBIS : MC_OTHER;
    } else {
        strcpy(m->info.a_name, "FLAC");
        s->codec = MC_FLAC;
    }
    return 0;
}

static void pull_close(Media *m) {}

const MReader mr_pull = { "FLAC", probe, pull_open, 0, 0, pull_close };
