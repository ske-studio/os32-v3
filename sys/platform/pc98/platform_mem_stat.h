#ifndef PLATFORM_MEM_STAT_H
#define PLATFORM_MEM_STAT_H

#include "os32_kapi_shared.h"
#include "kstack_hw.h"

extern u32 memmap_audit_runs, as_audit_runs, v86_return_audit_runs;
extern u32 memmap_audit_fail, as_audit_fail, v86_return_audit_fail;
extern u32 boot_pages_audit_runs, boot_pages_audit_fail;

static inline void platform_mem_stat(MemStat *snap, u32 size)
{
    if (size > __builtin_offsetof(MemStat, kstack_high_water))
        snap->kstack_high_water = kstack_high_water();
    snap->flags |= MEMSTAT_LEGACY_LOW | MEMSTAT_STACK_VALID | MEMSTAT_AUDIT_VALID;
    snap->audit_runs = memmap_audit_runs + as_audit_runs + v86_return_audit_runs +
                      boot_pages_audit_runs;
    snap->audit_fail = memmap_audit_fail + as_audit_fail + v86_return_audit_fail +
                      boot_pages_audit_fail;
}

#endif
