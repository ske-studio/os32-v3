#ifndef OS32_ENDIAN_BE_H
#define OS32_ENDIAN_BE_H
#include "types.h"

static inline u32 be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

#endif
