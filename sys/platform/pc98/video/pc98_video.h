#ifndef OS32_PC98_VIDEO_DISPLAY_H
#define OS32_PC98_VIDEO_DISPLAY_H
#include "gfx_hal.h"

extern GfxBackend gfx_backend_pegc __attribute__((weak));
int pegc_identify(void) __attribute__((weak));
void pegc_restore_text_sync(int hsync31) __attribute__((weak));
#endif
