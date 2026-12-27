#ifndef OS32_TRIDENT_DISPLAY_H
#define OS32_TRIDENT_DISPLAY_H
#include "gfx_hal.h"

extern GfxBackend gfx_backend_trident __attribute__((weak));
u32 trident_display_key(void) __attribute__((weak));
int trident_cancel_surfaces(void) __attribute__((weak));
int trident_collect(void) __attribute__((weak));
int trident_map(void) __attribute__((weak));
struct trident_resources;
const struct trident_resources *trident_resources_get(void) __attribute__((weak));
int trident_module_load(void) __attribute__((weak));
#endif
