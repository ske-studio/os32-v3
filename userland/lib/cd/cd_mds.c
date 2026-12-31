#include "cd_int.h"
#include "../../../sys/include/endian_le.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

extern KernelAPI *kapi;

/* Alcohol 1.x (BizHawk MDS_Format.cs)。各位置は記述の先頭から、
 * 曲の StartOffset だけは MDF の先頭から数える。 */
static int parse(CD *cd, const char *path, const u8 *buf, u32 len)
{
    if (len < 88 || memcmp(buf, "MEDIA DESCRIPTOR", 16) ||
        buf[16] != 1 || le16_rd(buf + 18) > 2) return OS32_ERR_IO;
    u32 sessions = le16_rd(buf + 20), pos = le32_rd(buf + 80);
    if (pos > len || sessions > (len - pos) / 24) return OS32_ERR_IO;
    for (u32 i = 1; i <= sessions; i++, pos += 24) {
        const u8 *session = buf + pos;
        u32 at = le32_rd(session + 20);
        if (le16_rd(session + 8) != i || at > len || session[10] > (len - at) / 80)
            return OS32_ERR_IO;
        for (int j = 0; j < session[10]; j++, at += 80) {
            const u8 *p = buf + at;
            if (!p[4] || p[4] > 99) continue;
            u32 extra = le32_rd(p + 12), footer = le32_rd(p + 52);
            if (!extra || extra > len - 8 || footer > len - 16)
                return OS32_ERR_IO;
            const char *name = "*.mdf";
            if (footer && le32_rd(buf + footer)) {
                u32 offset = le32_rd(buf + footer);
                u32 wide = le32_rd(buf + footer + 4);
                if (offset >= len) return OS32_ERR_IO;
                if (wide) {
                    static const u8 pattern[] = {'*',0,'.',0,'m',0,'d',0,'f',0};
                    if (wide != 1 || len - offset < sizeof(pattern) ||
                        memcmp(buf + offset, pattern, sizeof(pattern))) return OS32_ERR_IO;
                } else {
                    if (!memchr(buf + offset, 0, len - offset)) return OS32_ERR_IO;
                    name = (const char *)buf + offset;
                }
            }
            int file = !strcasecmp(name, "*.mdf") ? cd_companion(cd, path, ".mdf")
                                                   : cd_name_add(cd, path, name);
            if (file < 0) return OS32_ERR_IO;
            CdSpan s = {.track = p[4], .file = file, .stride = le16_rd(p + 16),
                        .lba = le32_rd(p + 36), .count = le32_rd(buf + extra + 4),
                        .off = le32_rd(p + 40) | ((u64)le32_rd(p + 44) << 32)};
            switch (p[0] & 7) {
            case 0:
                if (s.stride != 2336) return OS32_ERR_IO;
                s.mode = CD_MODE2;
                break;
            case 1: s.mode = CD_AUDIO; break;
            case 2: s.mode = CD_MODE1; break;
            case 3: case 4: case 5: case 7: s.mode = CD_MODE2; break;
            default: return OS32_ERR_IO;
            }
            if (cd_append(cd, s, i, le32_rd(buf + extra), 0)) return OS32_ERR_IO;
        }
    }
    return 0;
}

int cd_open_mds(CD *cd, const char *path)
{
    OS32_Stat64 st;
    if (kapi->sys_stat64(path, &st, sizeof(st)) < 0 || st.st_size_hi) return OS32_ERR_IO;
    u64 start;
    u32 len;
    u8 *buf = cd_descriptor(path, st.st_size_lo, 0, &start, &len);
    if (!buf) return OS32_ERR_IO;
    int rc = parse(cd, path, buf, len);
    free(buf);
    return rc;
}
