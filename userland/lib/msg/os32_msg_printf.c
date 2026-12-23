#include "os32_msg.h"
#include <stdio.h>
#include <string.h>

static void text(void *ctx, const char *p, unsigned len)
{
    int *total = ctx;
    if (*total < 0) return;
    if (fwrite(p, 1, len, stdout) != len) *total = -1;
    else *total += len;
}

static void arg(void *ctx, const char *spec, char conv, OS32_MsgArg a)
{
    int *total = ctx;
    if (*total < 0) return;
    int wide = spec[strlen(spec) - 2] == 'l';
    int rc;
    if (conv == 's') rc = printf(spec, a.s);
    else if (conv == 'd' || conv == 'i' || conv == 'c')
        rc = wide ? printf(spec, a.i) : printf(spec, (int)a.i);
    else
        rc = wide ? printf(spec, (unsigned long)a.i) : printf(spec, (unsigned)a.i);
    *total = rc < 0 ? -1 : *total + rc;
}

int os32_msg_printf(unsigned long id, const char *en, ...)
{
    static const OS32_MsgSink sink = { text, arg };
    const char *fmt = os32_msg(id, en);
    va_list ap;
    int total = 0;
    va_start(ap, en);
    if (!strchr(fmt, '$')) {
        total = vprintf(fmt, ap);
    } else {
        OS32_MsgArg a[9];
        int n = os32_msg_collect(en, ap, a);
        os32_msg_walk(fmt, a, n, &sink, &total);
    }
    va_end(ap);
    return total;
}
