#ifndef LANBENCH_CORE_H
#define LANBENCH_CORE_H

#include <stdint.h>
#include "../../lib/crc32_core.inc"

enum { LB_OK, LB_ALLOC, LB_CLOCK, LB_OPEN, LB_READ, LB_WRITE, LB_CONTENT, LB_TAIL, LB_CANCELLED };

static int transfer_result(int actual, unsigned wanted, int reading)
{
    if (actual >= 0 && (unsigned)actual == wanted) return LB_OK;
    return reading ? LB_READ : LB_WRITE;
}

static u32 initial_crc(void)
{
    return CRC32_INIT;
}
static char *decimal64(char buf[21], uint64_t value)
{
    char *p = buf + 20;
    *p = 0;
    do {
        *--p = '0' + value % 10;
        value /= 10;
    } while (value);
    return p;
}


static void pattern(u8 *buf, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) buf[i] = (u8)i;
}

/* One foreground step of the shell event loop is transfer, check and save.
 * The CLI checks a read once, after the last transfer, and times it apart. */
static int file_transfer(KernelAPI *api, int fd, int reading, unsigned remaining,
                         u8 *buf, int *result)
{
    unsigned n = remaining;
    if (n > 32768) n = 32768;
    int got = reading ? api->sys_read(fd, buf, n) : api->sys_write(fd, buf, n);
    *result = transfer_result(got, n, reading);
    return got;
}

static void file_check(int got, int reading, const u8 *buf, u32 *crc, unsigned *bytes, int *result)
{
    if (got <= 0) return;
    *crc = crc32_core_update(*crc, buf, got);
    *bytes += got;
    if (!reading || *result) return;
    for (int i = 0; i < got; ++i)
        if (buf[i] != (u8)i) { *result = LB_CONTENT; break; }
}

static void file_save(KernelAPI *api, int out, int got, const u8 *buf, int *result)
{
    if (got > 0 && !*result && out >= 0)
        *result = transfer_result(api->sys_write(out, buf, got), got, 0);
}

#endif
