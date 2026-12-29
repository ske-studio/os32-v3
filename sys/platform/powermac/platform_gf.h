#ifndef PLATFORM_GF_H
#define PLATFORM_GF_H
#include "types.h"
int gfp_route_to_card(void);
int gfp_route_to_host(void);
int gfp_route_check(void);
int gfp_route_select_host(void);
void gfp_console_safe(int on);
int gfp_route_safe(void) __attribute__((weak));
int gfp_map(u32 phys, u32 bytes, volatile u8 **va);
int gfp_unmap(volatile u8 *va, u32 bytes);
int pm_geforce_load(void);
int pm_geforce_loaded(void);
void *pm_gf_vram_va(u32 phys);
#endif
