#ifndef OS32_PLATFORM_GFX_INIT_H
#define OS32_PLATFORM_GFX_INIT_H

#include "types.h"
#include "pgalloc.h"

static inline u32 platform_gfx_surface_end(void)
{
    return pgalloc_arena_end();
}

void gfx_clear_planar_pages(u32 plane_size);

#endif
