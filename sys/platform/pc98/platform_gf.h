#ifndef PLATFORM_GF_H
#define PLATFORM_GF_H
#include "types.h"
#include "video/pc98_route.h"
#define gfp_route_to_card     pc98_route_to_gf
#define gfp_route_to_host     pc98_route_to_98
#define gfp_route_check       pc98_route_cell_check
#define gfp_route_select_host pc98_route_select_98
#define gfp_console_safe      pc98_console_set_safe
#define gfp_route_safe        pc98_route_safe
int gfp_map(u32 phys, u32 bytes, volatile u8 **va);
int gfp_unmap(volatile u8 *va, u32 bytes);
#endif
