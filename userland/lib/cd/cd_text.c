#include "cd_int.h"
#include "utf8.h"
#include <stdlib.h>
#include <string.h>

extern KernelAPI *kapi;

static char *from_sjis(const u8 *src, u32 *len)
{
    u16 (*jis)[94] = calloc(94, sizeof(*jis));
    if (!jis) return NULL;
    for (u32 cp = 0x80; cp <= 0xffff; cp++) {
        if (cp == 0x3400) cp = 0x4e00;
        if (cp == 0xa000) cp = 0xff00;
        u16 code = unicode_to_jis(cp);
        unsigned row = (code >> 8) - 0x21, col = (code & 255) - 0x21;
        if (row < 94 && col < 94) jis[row][col] = cp;
    }
    jis[0][0x41 - 0x21] = 0xff5e;
    jis[0][0x5d - 0x21] = 0xff0d;
    char *out = malloc(*len * 3 + 1), *p = out;
    if (!out) goto done;
    while (*src) {
        unsigned b = *src++, cp;
        if (b < 128) {
            *p++ = b;
            continue;
        }
        if (b >= 0xa1 && b <= 0xdf) {
            cp = 0xff61 + b - 0xa1;
        } else {
            unsigned trail = *src;
            if (trail >= 0x40) src++;
            cp = 0;
            if (((b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xef)) &&
                trail >= 0x40 && trail != 0x7f && trail <= 0xfc) {
                unsigned row = (b - (b < 0xa0 ? 0x81 : 0xc1)) * 2;
                unsigned col = trail - 0x40 - (trail > 0x7f);
                cp = jis[row + col / 94][col % 94];
            }
            if (!cp) {
                *p++ = '?';
                continue;
            }
        }
        if (cp >= 0x800) {
            *p++ = 0xe0 | (cp >> 12);
            *p++ = 0x80 | ((cp >> 6) & 63);
        } else {
            *p++ = 0xc0 | (cp >> 6);
        }
        *p++ = 0x80 | (cp & 63);
    }
    *p = 0;
    *len = p - out;
done:
    free(jis);
    return out;
}

char *cd_text_load(const char *path, u32 *len)
{
    OS32_Stat64 st;
    if (kapi->sys_stat64(path, &st, sizeof(st)) < 0 ||
        st.st_size_hi || st.st_size_lo > 65536) return NULL;
    *len = st.st_size_lo;
    char *buf = malloc(*len + 1);
    if (!buf) return NULL;
    int fd = kapi->sys_open(path, O_RDONLY | KAPI_O_LARGEFILE);
    int n = fd < 0 ? -1 : kapi->sys_read(fd, buf, *len);
    if (fd >= 0) kapi->sys_close(fd);
    if (n != (int)*len || memchr(buf, 0, *len)) {
        free(buf);
        return NULL;
    }
    buf[n] = 0;
    if (n >= 3 && !memcmp(buf, "\xef\xbb\xbf", 3)) {
        *len -= 3;
        memmove(buf, buf + 3, *len + 1);
    }
    for (const u8 *p = (u8 *)buf; *p;) {
        utf8_decode_t d = utf8_decode(p);
        if (*p >= 128 && d.bytes_used == 1) {
            char *out = from_sjis((u8 *)buf, len);
            free(buf);
            return out;
        }
        p += d.bytes_used;
    }
    return buf;
}

char *cd_word(char **line)
{
    char *p = *line + strspn(*line, " \t");
    char *end;
    if (*p == '"') {
        end = strchr(++p, '"');
        if (!end) return NULL;
    } else {
        end = p + strcspn(p, " \t");
    }
    if (*end) *end++ = 0;
    *line = end;
    return *p ? p : NULL;
}

int cd_number(char *s, unsigned limit)
{
    if (!s || *s < '0' || *s > '9') return -1;
    char *end;
    unsigned long n = strtoul(s, &end, 10);
    return *end || n > limit ? -1 : (int)n;
}

int cd_timestamp(char *s, u32 *out)
{
    if (!s) return -1;
    char *sec = strchr(s, ':');
    if (!sec) return -1;
    *sec++ = 0;
    char *frame = strchr(sec, ':');
    if (!frame) return -1;
    *frame++ = 0;
    int m = cd_number(s, 99), b = cd_number(sec, 59), f = cd_number(frame, 74);
    if (m < 0 || b < 0 || f < 0) return -1;
    *out = (m * 60 + b) * 75 + f;
    return 0;
}
