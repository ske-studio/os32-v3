#ifndef ARCH_VRAM_H
#define ARCH_VRAM_H
#include "types.h"

static inline void arch_vram_write16_le(volatile void *p, u16 v)
{
    *(volatile u16 *)p = v;
}

static inline void arch_vram_write32_le(volatile void *p, u32 v)
{
    *(volatile u32 *)p = v;
}
#endif
