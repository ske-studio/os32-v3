#ifndef LANBENCH_CORE_H
#define LANBENCH_CORE_H

#include "../../lib/crc32_core.inc"

enum { LB_OK, LB_ALLOC, LB_CLOCK, LB_OPEN, LB_READ, LB_WRITE, LB_CONTENT, LB_TAIL };

static int transfer_result(int actual, unsigned wanted, int reading)
{
    if (actual >= 0 && (unsigned)actual == wanted) return LB_OK;
    return reading ? LB_READ : LB_WRITE;
}

static u32 initial_crc(void)
{
    return CRC32_INIT;
}
#endif
