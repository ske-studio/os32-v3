// newlib nano lacks z, j and ll. These commands use fixed format strings
// (printf builds its format from flags, a width/precision pair and a type).
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>

static inline int command_printf(const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    int result;
    va_start(ap, fmt);
    if (strstr(fmt, "%zu")) {
        strcpy(buf, fmt);
        for (char *p = buf; (p = strstr(p, "%zu")); p += 3)
            p[1] = '0';
        result = vprintf(buf, ap);
    } else if (strstr(fmt, "*.*ll")) {
        // sbase printf parses integers with strtol/strtoul.
        int width = va_arg(ap, int);
        int precision = va_arg(ap, int);
        long value = (long)va_arg(ap, long long);
        // The format belongs to printf's writable temporary allocation.
        char *p = strstr((char *)fmt, "ll");
        p[1] = p[2];
        p[2] = 0;
        result = printf(fmt, width, precision, value);
    } else if (strstr(fmt, "%07j")) {
        // od offsets fit in off_t.
        strcpy(buf, fmt);
        buf[3] = 'l';
        result = printf(buf, (long)va_arg(ap, intmax_t));
    } else if (strstr(fmt, "*ll")) {
        // od can print an entire eight-byte word.
        int width = va_arg(ap, int);
        uint64_t word = va_arg(ap, long long);
        char type = fmt[6];
        int base = type == 'x' ? 16 : type == 'o' ? 8 : 10;
        int negative = type == 'd' && (int64_t)word < 0;
        if (negative)
            word = -word;
        char *end = buf + sizeof(buf);
        *--end = 0;
        do {
            *--end = "0123456789abcdef"[word % base];
            word /= base;
        } while (word);
        if (negative)
            *--end = '-';
        result = printf(" %*s", fmt[2] == '-' ? -width : width, end);
    } else {
        result = vprintf(fmt, ap);
    }
    va_end(ap);
    return result;
}
#define printf command_printf
