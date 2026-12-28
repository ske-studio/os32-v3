#ifndef OS32_PPC_PMAP_H
#define OS32_PPC_PMAP_H
#include "ppc_oea.h"
#include "platform_of_layout.h"
struct pm_region { u32 start, size; };
struct pm_regions { u32 count; struct pm_region v[PM_REGION_COUNT]; };
#endif
