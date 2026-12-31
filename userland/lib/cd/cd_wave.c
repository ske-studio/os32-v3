#include "cd_int.h"
#include "../../../sys/include/endian_le.h"
#include <string.h>

extern KernelAPI *kapi;

int cd_wave_open(const char *path, u64 *off, u32 *bytes)
{
    int fd = kapi->sys_open(path, O_RDONLY);
    if (fd < 0) return OS32_ERR_IO;
    int rc = OS32_ERR_IO, pcm = 0;
    u8 buf[16];
    if (kapi->sys_read(fd, buf, 12) != 12) goto done;
    if (memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) {
        rc = OS32_ERR_NOSYS;
        goto done;
    }
    u64 end = 8ULL + le32_rd(buf + 4);
    for (u64 pos = 12; pos + 8 <= end;) {
        OS32_Off64 at = {pos, pos >> 32}, actual;
        if (kapi->sys_lseek64(fd, &at, 0, &actual) ||
            kapi->sys_read(fd, buf, 8) != 8) break;
        u32 size = le32_rd(buf + 4);
        pos += 8;
        if (pos + size > end) break;
        if (!memcmp(buf, "fmt ", 4)) {
            if (size < 16 || kapi->sys_read(fd, buf, 16) != 16) break;
            if (le16_rd(buf) != 1 || le16_rd(buf + 2) != 2 ||
                le32_rd(buf + 4) != 44100 || le16_rd(buf + 14) != 16) {
                rc = OS32_ERR_NOSYS;
                break;
            }
            pcm = 1;
        } else if (pcm && !memcmp(buf, "data", 4)) {
            if (!size || size % 4) break;
            *off = pos;
            *bytes = size;
            rc = 0;
            break;
        }
        pos += (u64)size + (size & 1);
    }
done:
    kapi->sys_close(fd);
    return rc;
}
