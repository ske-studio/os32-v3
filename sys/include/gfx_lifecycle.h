#ifndef OS32_GFX_LIFECYCLE_H
#define OS32_GFX_LIFECYCLE_H
#include "types.h"
#include <stdbool.h>

bool gfx_foreground_due(u32 now);
void gfx_foreground_poll(void);
void gfx_owner_exit(int id);
void gfx_display_failed(void);
void gfx_display_heat_stopped(bool was_active);
void gfx_display_stopped(void);
#endif
