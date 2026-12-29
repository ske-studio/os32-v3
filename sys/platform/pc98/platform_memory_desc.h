/* PC-9821 geometry and attributes. Include through include/platform_memory.h. */
#ifndef PC98_PLATFORM_MEMORY_DESC_H
#define PC98_PLATFORM_MEMORY_DESC_H

#include "memmap.h"
#define PLATFORM_KHEAP_ARENA_BYTES 0
#include "pc98.h"

/* HDD input is dead once the loader has checked the decompressed CRC. */
static inline int platform_boot_staging_in_use(void) { return 0; }

static const struct platform_memory_geometry platform_memory_geometry = {
    MEM_SYSTEM_SPACE_BASE, MEM_SYSTEM_SPACE_BASE, MEM_SYSTEM_SPACE_END,
    MEM_HIGH_RAM_BASE, MEM_PHYS_RAM_CEILING
};

static const struct platform_memory_attributes platform_memory_attributes = {
    { {TVRAM_CHAR_BASE, TVRAM_CG_WINDOW},
      {GVRAM_PLANE_B, GVRAM_BRG_END}, {GVRAM_PLANE_I, GVRAM_I_END} },
    {MEM_BIOS_ROM_START, MEM_BIOS_ROM_END + 1},
    {MEM_CONV_END, MEM_BIOS_ROM_END + 1},
    {0, MEM_NULL_GUARD_END + 1}, ~0U
};

static inline int platform_memory_uc_ram(u32 i, struct platform_memory_span *out)
{
    (void)i;
    (void)out;
    return 0;
}

#endif /* PC98_PLATFORM_MEMORY_DESC_H */
