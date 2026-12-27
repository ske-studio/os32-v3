#ifndef ARCH_VRAM_H
#define ARCH_VRAM_H
#include "types.h"

static inline void arch_vram_write16_le(volatile void *p, u16 v)
{
    __asm__ volatile("sthbrx %0,0,%1" : : "r"(v), "r"(p) : "memory");
}

static inline void arch_vram_write32_le(volatile void *p, u32 v)
{
    __asm__ volatile("stwbrx %0,0,%1" : : "r"(v), "r"(p) : "memory");
}
#endif
