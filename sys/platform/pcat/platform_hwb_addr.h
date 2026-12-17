#ifndef PLATFORM_HWB_ADDR_H
#define PLATFORM_HWB_ADDR_H

/* Compile probe only. The machine provider is still missing. */
u32 platform_hwb_bar(u32 bdf, u32 bar, u32 space, u32 base, u32 offset, u32 bytes, u32 *addr);
u32 platform_hwb_fill_check(u32 addr, u32 width, u32 bytes);

#endif
