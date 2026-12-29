/* ======================================================================== */
/*  HEXDUMP.C -- 16進ダンプ表示                                               */
/*                                                                          */
/*  Usage: hexdump [-n COUNT] [FILE]                                         */
/*  標準的な16進ダンプ形式でファイル内容を表示する。                             */
/*  stdin からも読み取り可能 (パイプ対応)                                      */
/* ======================================================================== */
#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_hexdump.h"
#include "rt/out.h"
#include <string.h>

static KernelAPI *api;

static char *put_hex(char *p, u32 value, int width)
{
    static const char digits[] = "0123456789abcdef";
    for (int i = width - 1; i >= 0; i--) {
        p[i] = digits[value & 15];
        value >>= 4;
    }
    return p + width;
}

static void dump_buffer(const unsigned char *buf, int len, u32 base)
{
    for (int offset = 0; offset < len; offset += 16) {
        char line[80]; /* 位置 10 + 16進 49 + ASCII 18 + 終端の縦線と改行と NUL */
        char *p = put_hex(line, base + offset, 8);
        *p++ = ' ';
        *p++ = ' ';
        for (int j = 0; j < 16; j++) {
            if (offset + j < len) {
                p = put_hex(p, buf[offset + j], 2);
            } else {
                *p++ = ' ';
                *p++ = ' ';
            }
            *p++ = ' ';
            if (j == 7) *p++ = ' ';
        }
        *p++ = ' ';
        *p++ = '|';
        for (int j = 0; j < 16 && offset + j < len; j++) {
            unsigned char c = buf[offset + j];
            *p++ = c >= 0x20 && c <= 0x7e ? c : '.';
        }
        *p++ = '|';
        *p++ = '\n';
        *p = '\0';
        os32_out("%s", line);
    }
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    static unsigned char buf[65536];
    u32 max_bytes = 0xffffffffu;
    int fd;
    int sz = 0;
    int i;
    const char *filepath = NULL;

    api = kapi;
    if (kapi->sys_isatty(1)) os32_msg_bind("app:hexdump", kapi->mem_alloc, MSG_HEXDUMP_BUF_BYTES);

    /* オプション解析 */
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            if (argv[i][1] == 'n' && argv[i][2] == '\0') {
                /* -n COUNT */
                if (i + 1 < argc) {
                    const char *p;
                    i++;
                    max_bytes = 0;
                    p = argv[i];
                    while (*p >= '0' && *p <= '9') {
                        max_bytes = max_bytes * 10 + (*p - '0');
                        p++;
                    }
                }
            } else {
                os32_out(os32_msg(M_OPTION), argv[i]);
                return 1;
            }
        } else {
            filepath = argv[i];
        }
    }

    if (filepath) {
        fd = api->sys_open(filepath, KAPI_O_RDONLY);
        if (fd < 0) {
            os32_out(fd == OS32_ERR_OVERFLOW ? os32_msg(M_TOO_LARGE) : os32_msg(M_MISSING), filepath);
            return 1;
        }
    } else {
        /* stdin */
        if (api->sys_isatty(0)) {
            os32_out("Usage: hexdump [-n COUNT] [FILE]\n");
            return 1;
        }
        fd = 0;
    }

    u32 offset = 0, used = 0;
    while (offset + used < max_bytes) {
        u32 room = sizeof(buf) - used;
        u32 left = max_bytes - offset - used;
        sz = api->sys_read(fd, buf + used, left < room ? left : room);
        if (sz <= 0) break;
        used += sz;
        if (used == sizeof(buf)) {
            dump_buffer(buf, used, offset);
            offset += used;
            used = 0;
        }
    }
    if (filepath) api->sys_close(fd);
    if (sz < 0) {
        os32_out(os32_msg(M_READ_FAILED), filepath ? filepath : "(stdin)");
        return 1;
    }
    if (used) dump_buffer(buf, used, offset);
    if (offset || used || !max_bytes) {
        char end[9];
        *put_hex(end, offset + used, 8) = '\0';
        os32_out("%s\n", end);
    }
    return 0;
}
