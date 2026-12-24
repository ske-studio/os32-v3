#ifndef OS32_DECIMAL64_H
#define OS32_DECIMAL64_H

/* 20 decimal digits and the terminating NUL. */
static inline char *os32_decimal64(char buf[21], unsigned long long value)
{
    char *p = buf + 20;
    *p = 0;
    do {
        *--p = '0' + value % 10;
        value /= 10;
    } while (value);
    return p;
}

#endif
