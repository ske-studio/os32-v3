/* PPC_KBOOT_DESIGN §4 R1: B2 proves [1,15)MiB; discard [15,16)MiB.
 * The HPT is outside managed RAM. Compatibility reservations below 1MiB
 * do not describe actual PowerMac ROM or devices. */
#ifndef POWERMAC_PLATFORM_MEMORY_DESC_H
#define POWERMAC_PLATFORM_MEMORY_DESC_H
#define PM_BOOT_MEM_KB 16384U
#include "memmap.h"
#include "platform_ppc_memmap.h"
/* Resident KCG cache plus the existing VFS/USB and console allocations. */
#define PM_CONSOLE_HEAP_BYTES (1024u * 1024u)
#define PLATFORM_KHEAP_ARENA_BYTES PM_CONSOLE_HEAP_BYTES
#define PM_MEMORY_LEGACY_END 0x00f00000UL
#define PM_MEMORY_ADMITTED_END 0x01000000UL
#define PM_MEMORY_COMPAT_FIRST 0x000a0000UL
#define PM_MEMORY_COMPAT_END 0x00100000UL

static const struct platform_memory_geometry platform_memory_geometry = {
    PM_MEMORY_LEGACY_END, PM_MEMORY_LEGACY_END, PM_MEMORY_ADMITTED_END,
    PM_MEMORY_ADMITTED_END, MEM_PHYS_RAM_CEILING
};
static const struct platform_memory_attributes platform_memory_attributes = {
    { {0, 0}, {0, 0}, {0, 0} },
    {PM_MEMORY_COMPAT_FIRST, PM_MEMORY_COMPAT_END},
    {PM_MEMORY_COMPAT_FIRST, PM_MEMORY_COMPAT_END},
    {0, MEM_1MB}, MEM_DEVICE_APERTURE_BASE,
    {PM_GF_BAR2_VA, MEM_APP_BAND_BASE}
};

#endif /* POWERMAC_PLATFORM_MEMORY_DESC_H */
