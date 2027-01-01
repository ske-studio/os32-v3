#ifndef OS32_TRIDENT_DISPLAY_H
#define OS32_TRIDENT_DISPLAY_H
#include "gfx_hal.h"

/* V:752-756: newer chips double the line buffer for sources wider than this.
 * The 9682 showed only the left 128 of 640 pixels (TRIDENT_OVERLAY_DESIGN 9). */
#define TRI_VIDEO_LINE 384

extern GfxBackend gfx_backend_trident __attribute__((weak));
u32 trident_display_key(void) __attribute__((weak));
int trident_cancel_surfaces(void) __attribute__((weak));
int trident_collect(void) __attribute__((weak));
int trident_map(void) __attribute__((weak));
struct trident_resources;
const struct trident_resources *trident_resources_get(void) __attribute__((weak));
int trident_module_load(void) __attribute__((weak));
#endif
