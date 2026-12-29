/* Internal, link-time platform memory contract. All spans are half-open. */
#ifndef KERNEL_PLATFORM_MEMORY_H
#define KERNEL_PLATFORM_MEMORY_H

#include "types.h"
#include "sys/kern/mm/paging.h"

struct platform_memory_geometry {
    u32 legacy_end, system_first, system_end, high_first, ram_ceiling;
};

#define PLATFORM_MEMORY_NATIVE_UC_COUNT 3
struct platform_memory_span { u32 first, end; };
struct platform_memory_attributes {
    struct platform_memory_span native_uc[PLATFORM_MEMORY_NATIVE_UC_COUNT];
    struct platform_memory_span bios_rom;
    struct platform_memory_span low_device; /* Ledger FIXED/UC, not PTE policy. */
    struct platform_memory_span low_absent;
    u32 unaudited_first;
    struct platform_memory_span unaudited;
};

/* Confirmed high RAM end PFN; zero when no high RAM was confirmed.
 * Called once before paging, with IF=0. */
u32 platform_memory_probe_high(void);
/* Ascending high RAM exclusions, half-open PFNs. Zero ends the list. */
int platform_memory_high_hole(u32 i, struct platform_memory_span *out);

/* Nonzero while the boot staging RAM still holds data the kernel reads. */
int platform_boot_staging_in_use(void);

#include "platform_memory_desc.h"
int platform_memory_uc_ram(u32 i, struct platform_memory_span *out);

static inline int platform_span_has(const struct platform_memory_span *s, u32 a)
{
    return a >= s->first && a < s->end;
}

static inline u32 native_cache_bits(u32 a)
{
    for (u32 i = 0; i < PLATFORM_MEMORY_NATIVE_UC_COUNT; i++)
        if (platform_span_has(&platform_memory_attributes.native_uc[i], a))
            return PTE_PCD;
    return 0;
}

#endif /* KERNEL_PLATFORM_MEMORY_H */
