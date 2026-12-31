#include "cd_int.h"
#include "../../../sys/include/endian_le.h"
#include <stdlib.h>

/* DiscJuggler (BizHawk CDI_format.cs)。記述の可変長の欄はまとめて進める。 */
static int parse(CD *cd, const u8 *buf, u32 len, u64 data_end)
{
    static const u32 widths[] = {2048, 2336, 2352, 2368, 2448};
    u64 off = 0;
    u32 pos = 1;
    for (int session = 1; session <= buf[0]; session++) {
        if (len - pos < 15) return OS32_ERR_IO;
        int tracks = buf[pos + 1];
        if (!tracks) return OS32_ERR_IO;
        pos += 15;
        for (int i = 0; i < tracks; i++) {
            if (len - pos < 48) return OS32_ERR_IO;
            pos += 48 + buf[pos + 16];
            if (pos > len || len - pos < 6 || le16_rd(buf + pos - 2) != 0x98)
                return OS32_ERR_IO;
            u32 indexes = le16_rd(buf + pos), gap = le32_rd(buf + pos + 2);
            if (indexes < 2 || indexes > (len - pos - 6) / 4) return OS32_ERR_IO;
            pos += 2 + indexes * 4;
            u32 blocks = le32_rd(buf + pos);
            pos += 4;
            for (u32 b = 0; b < blocks; b++) {
                for (int k = 0; k < 18; k++) {
                    if (pos >= len || buf[pos] >= len - pos) return OS32_ERR_IO;
                    pos += 1 + buf[pos];
                }
            }
            if (len - pos < 174) return OS32_ERR_IO;
            const u8 *p = buf + pos;
            u32 read_mode = le32_rd(p + 42), count = le32_rd(p + 22);
            if (p[2] > 2 || read_mode > 4 || gap >= count ||
                le32_rd(p + 10) != (u32)session - 1 || le32_rd(p + 14) != (u32)i)
                return OS32_ERR_IO;
            CdSpan s = {.track = cd->toc.tracks + 1, .mode = p[2], .off = off,
                        .stride = widths[read_mode], .count = count, .lba = cd->toc.leadout};
            /* セッション先頭の INDEX 00 はセッション間隔に含まれる。 */
            if (!i) {
                if (session > 1) s.lba += cd_session_gap(cd);
                s.off += (u64)gap * s.stride;
                s.count -= gap;
            }
            off += (u64)count * s.stride;
            if (off > data_end || cd_append(cd, s, session, gap, i ? gap : 0))
                return OS32_ERR_IO;
            pos += 174;
        }
    }
    return 0;
}

int cd_open_cdi(CD *cd, const char *path)
{
    if (cd_name_add(cd, path, path) < 0) return OS32_ERR_IO;
    u64 start;
    u32 len;
    u8 *buf = cd_descriptor(path, cd->file[0].size, 4, &start, &len);
    if (!buf) return OS32_ERR_IO;
    int rc = parse(cd, buf, len, start);
    free(buf);
    return rc;
}
