#ifndef OS32_PC98_VIDEO_DISPLAY_H
#define OS32_PC98_VIDEO_DISPLAY_H
#include "gfx_hal.h"

int pc98_start_selected_mode(int legacy200, u8 *const planes[], u32 plane_bytes);
int pc98_session_read_scan(u8 *pixels, u32 bytes);
extern GfxBackend gfx_backend_pegc __attribute__((weak));
u32 pegc_window_base(void);
int pegc_select_window(u32 base);
int pegc_identify(void) __attribute__((weak));
void pegc_restore_text_sync(int hsync31) __attribute__((weak));
#endif
