#include "os32api.h"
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

    const char *s = "";
    va_list args;
    va_start(args, fmt);
    while (*s || *fmt) {
        char c;
        if (*s) {
            c = *s++;
        } else {
            c = *fmt++;
            if (c == '%') {
                c = *fmt++;
                if (c == 's') {
                    s = va_arg(args, const char *);
                    continue;
                }
                if (c == 'c') c = va_arg(args, int);
            }
        }
        buf[used++] = c;
        if (used == sizeof(buf) && !flush()) goto done;
    }
    if (output == TTY) flush();
done:
    va_end(args);
}
