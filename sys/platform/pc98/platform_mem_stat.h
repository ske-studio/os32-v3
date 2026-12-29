#ifndef PLATFORM_MEM_STAT_H
#define PLATFORM_MEM_STAT_H

#include "os32_kapi_shared.h"
#include "kstack_hw.h"

static inline void platform_mem_stat(MemStat *snap, u32 size)
{
    if (size > __builtin_offsetof(MemStat, kstack_high_water))
        snap->kstack_high_water = kstack_high_water();
    snap->flags |= MEMSTAT_LEGACY_LOW | MEMSTAT_STACK_VALID;
}

#endif
