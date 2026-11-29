#ifndef OS32_PLATFORM_GFX_INIT_H
#define OS32_PLATFORM_GFX_INIT_H

#include "types.h"

#ifdef GFX_MEASURE_DIAG
int platform_gfx_s1_session(int mode);
#endif

void gfx_clear_planar_pages(u32 plane_size);

#endif
