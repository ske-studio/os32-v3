#include "os32api.h"
#include <string.h>
#include "out.h"
#include <stdarg.h>
#include <stdlib.h>

extern KernelAPI *kapi;

static char buf[1024];
static int used;
static enum { UNKNOWN, TTY, REDIRECTED } output;

static int flush(void)
{
    int len = used;
    const char *p = buf;
    used = 0;
    while (len > 0) {
        int n = kapi->sys_write(1, p, len);
        if (n <= 0) return 0;
        p += n;
        len -= n;
    }
    return 1;
}

static void flush_at_exit(void)
{
    flush();
}

void os32_out(const char *fmt, ...)
{
    if (output == UNKNOWN) {
        output = kapi->sys_isatty(1) ? TTY : REDIRECTED;
        if (output == REDIRECTED) atexit(flush_at_exit);
    }

    va_list args;
    va_start(args, fmt);
    while (*fmt) {
        char c = *fmt++;
        if (c == '%') {
            c = *fmt++;
            if (c == 's') {
                const char *s = va_arg(args, const char *);
                size_t left = strlen(s);
                while (left) {
                    size_t n = sizeof(buf) - used;
                    if (n > left) n = left;
                    memcpy(buf + used, s, n);
                    used += n;
                    s += n;
                    left -= n;
                    if (used == sizeof(buf) && !flush()) goto done;
                }
                continue;
            }
            if (c == 'c') c = va_arg(args, int);
        }
        buf[used++] = c;
        if (used == sizeof(buf) && !flush()) goto done;
    }
    if (output == TTY) flush();
done:
    va_end(args);
}
