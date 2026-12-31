#include "cd_int.h"
#include "../../../sys/include/endian_be.h"
#include <stdlib.h>
#include <string.h>

/* Nero のチャンク (MAME cdrom.cpp、BizHawk NRG_format.cs、NP2kai cdd_nrg.c)。 */
static u64 offset(const u8 *p, int width)
{
    return width == 4 ? be32(p) : ((u64)be32(p) << 32) | be32(p + 4);
}

static int format(CdSpan *s, u32 code)
{
    switch (code) {
    case 0: s->mode = CD_MODE1; s->stride = 2048; break;
    case 2: s->mode = CD_MODE2; s->stride = 2048; break;
    case 3: s->mode = CD_MODE2; s->stride = 2336; break;
    case 5: s->mode = CD_MODE1; s->stride = 2352; break;
    case 6: s->mode = CD_MODE2; s->stride = 2352; break;
    case 7: s->mode = CD_AUDIO; s->stride = 2352; break;
    case 15: s->mode = CD_MODE1; s->stride = 2448; break;
    case 16: s->mode = CD_AUDIO; s->stride = 2448; break;
    case 17: s->mode = CD_MODE2; s->stride = 2448; break;
    default: return -1;
    }
    return 0;
}

static int parse(CD *cd, const u8 *buf, u32 len, u64 data_end)
{
    u32 starts[100];
    memset(starts, -1, sizeof(starts));
    int session = 0;
    while (len >= 8) {
        const u8 *tag = buf, *p = buf + 8;
        u32 bytes = be32(buf + 4);
        if (bytes > len - 8) return OS32_ERR_IO;
        buf = p + bytes;
        len -= bytes + 8;
        if (!memcmp(tag, "END!", 4)) return bytes ? OS32_ERR_IO : 0;
        if (!memcmp(tag, "CUEX", 4) || !memcmp(tag, "CUES", 4)) {
            if (bytes % 8) return OS32_ERR_IO;
            for (; p < buf; p += 8) {
                if (p[2] != 1 || !p[1] || p[1] == 0xaa) continue;
                int n = (p[1] >> 4) * 10 + (p[1] & 15);
                if (n > 99) return OS32_ERR_IO;
                starts[n] = tag[3] == 'X' ? be32(p + 4) :
                            (u32)((p[5] * 60 + p[6]) * 75 + p[7] - 150);
            }
            continue;
        }
        int dao = !memcmp(tag, "DAOX", 4) || !memcmp(tag, "DAOI", 4);
        if (!dao && memcmp(tag, "ETNF", 4) && memcmp(tag, "ETN2", 4)) {
            if (!memcmp(tag, "TINF", 4)) return OS32_ERR_IO;
            continue;
        }
        session++;
        int width = tag[3] == 'X' || tag[3] == '2' ? 8 : 4;
        int step = dao ? 18 + 3 * width : (width == 8 ? 32 : 20);
        if (dao) {
            if (bytes < 22 || !p[20] || p[21] < p[20] ||
                bytes - 22 != (u32)(p[21] - p[20] + 1) * step) return OS32_ERR_IO;
            p += 22;
        }
        if (p == buf || (buf - p) % step) return OS32_ERR_IO;
        for (; p < buf; p += step) {
            if (cd->toc.tracks >= 99) return OS32_ERR_IO;
            CdSpan s = {.track = cd->toc.tracks + 1};
            u64 size;
            u32 gap = 0, recorded = 0;
            if (dao) {
                if (format(&s, p[14]) || s.stride != (u32)(p[12] * 256 + p[13]))
                    return OS32_ERR_IO;
                u64 first = offset(p + 18, width);
                s.off = offset(p + 18 + width, width);
                u64 end = offset(p + 18 + 2 * width, width);
                if (first > s.off || s.off >= end || (s.off - first) % s.stride)
                    return OS32_ERR_IO;
                gap = (s.off - first) / s.stride;
                s.lba = cd->toc.leadout;
                if (session == (int)cd->toc.sessions) {
                    recorded = gap;
                    s.off = first;
                } else if (session > 1) s.lba += cd_session_gap(cd);
                if (starts[s.track] != (u32)-1) {
                    if (starts[s.track] < recorded) return OS32_ERR_IO;
                    s.lba = starts[s.track] - recorded;
                }
                size = end - s.off;
            } else {
                if (format(&s, be32(p + width * 2))) return OS32_ERR_IO;
                s.off = offset(p, width);
                size = offset(p + width, width);
                s.lba = be32(p + width * 2 + 4);
            }
            if (s.off > data_end || size > data_end - s.off || size % s.stride)
                return OS32_ERR_IO;
            s.count = size / s.stride;
            if (cd_append(cd, s, session, gap, recorded)) return OS32_ERR_IO;
        }
    }
    return OS32_ERR_IO;
}

int cd_open_nrg(CD *cd, const char *path)
{
    if (cd_name_add(cd, path, path) < 0) return OS32_ERR_IO;
    u64 start;
    u32 len;
    u8 *buf = cd_descriptor(path, cd->file[0].size, 12, &start, &len);
    if (!buf) return OS32_ERR_IO;
    int rc = parse(cd, buf, len, start);
    free(buf);
    return rc;
}
