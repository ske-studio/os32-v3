#ifndef OS32_PPC_CPU_FAMILY_H
#define OS32_PPC_CPU_FAMILY_H
#include "ppc_oea.h"

#ifdef __ASSEMBLER__
/* 7400 and 7410 differ only in bit 15 of the PVR version. */
.macro ppc_skip_unless_7400_pair scratch, target
    mfpvr \scratch
    rlwinm \scratch,\scratch,16,17,31
    cmpwi \scratch,PPC_PVR_7400
    bne \target
.endm

.macro ppc_switch_dr value, scratch
    ppc_skip_unless_7400_pair \scratch,991f
    dssall
    sync
    mtmsr \value
    sync
    isync
    b 992f
991:
    mtmsr \value
    isync
992:
.endm
#else
enum ppc_family { PPC_UNKNOWN, PPC_7400_PAIR, PPC_7450_PAIR };

static inline u32 ppc_mfpvr(void)
{
#ifdef PPC_CPU_HOST_TEST
    return ppc_read_pvr();
#else
    u32 raw;
    __asm__ volatile("mfpvr %0" : "=r"(raw));
    return raw;
#endif
}

static inline enum ppc_family ppc_family_of(u32 raw)
{
    u32 version = raw >> 16;
    if (version == PPC_PVR_7400 || version == PPC_PVR_7410)
        return PPC_7400_PAIR;
    if (version == PPC_PVR_7450 || version == PPC_PVR_7455)
        return PPC_7450_PAIR;
    return PPC_UNKNOWN;
}

static inline void ppc_boot_cpu_init(int old_pair, u32 raw, void (*note_pvr)(u32))
{
    if (old_pair) {
        if (note_pvr) note_pvr(raw);
        ppc_cpu_disable_bats(raw);
        ppc_cpu_power_init(raw);
    } else {
        if (ppc_family_of(raw) != PPC_7400_PAIR) ppc_stop();
        if (note_pvr) note_pvr(raw);
        ppc_7400_disable_bats();
        ppc_7400_power_init();
    }
}
#endif
#endif
