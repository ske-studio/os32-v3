#ifndef OS32_CIRRUS_DISPLAY_H
#define OS32_CIRRUS_DISPLAY_H
#include "gfx_hal.h"

extern GfxBackend gfx_backend_cirrus __attribute__((weak));
int cirrus_identify(void) __attribute__((weak));
int cirrus_explicitly_selected(void);
#endif
