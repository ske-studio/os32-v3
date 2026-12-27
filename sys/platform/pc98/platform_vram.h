#ifndef PLATFORM_VRAM_H
#define PLATFORM_VRAM_H
#include "memmap.h"

static inline void *platform_vram_va(u32 phys)
{
    return (void *)P2V_IO(phys);
}
#endif
