#ifndef OS32_TRIDENT_DISPLAY_H
#define OS32_TRIDENT_DISPLAY_H
#include "gfx_hal.h"

extern GfxBackend gfx_backend_trident __attribute__((weak));
int trident_boot_reserve(void) __attribute__((weak));
#endif
