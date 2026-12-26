#ifndef PLATFORM_MEM_STAT_H
#define PLATFORM_MEM_STAT_H

#include "os32_kapi_shared.h"
#include "kdebug_resident_contract.h"
#include "pgalloc.h"

static inline void platform_mem_stat_pre(MemStat *snap, u32 size)
{
    (void)snap;
    (void)size;
}

static inline void platform_mem_stat_diag(MemStat *snap)
{
#if PM_LOAD_KDEBUG
    extern int kselftest_pass, kselftest_fail;
    snap->kselftest_pass = kselftest_pass;
    snap->kselftest_fail = kselftest_fail;
    snap->kdebug_state = kdebug.state;
    snap->kdebug_pair_crc = kdebug.pair_crc;
    snap->kdebug_pages = kdebug.pages;
    snap->kdebug_owner_pages = kdebug.state == KDEBUG_RUNNING && kdebug.owner ?
        ledger_owner_pages(kdebug.owner) : 0;
    snap->kdebug_open_count = kdebug.open_count;
#else
    (void)snap; /* mem_stat zeroes the snapshot, including the OFF state. */
#endif
}

#endif
