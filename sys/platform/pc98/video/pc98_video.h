#ifndef OS32_PC98_VIDEO_DISPLAY_H
#define OS32_PC98_VIDEO_DISPLAY_H
#include "gfx_hal.h"

int pc98_start_selected_mode(int legacy200, u8 *const planes[], u32 plane_bytes);
int pc98_session_read_scan(u8 *pixels, u32 bytes);
extern GfxBackend gfx_backend_pegc __attribute__((weak));
extern const struct native_ops pegc_native_ops;
void pegc_draw_release(void *ctx);
int pegc_apply_palette(void *provider, u32 first, u32 count, const u32 *colors);
u32 pegc_window_base(void);
int pegc_select_window(u32 base);
int pegc_identify(void) __attribute__((weak));
void pegc_restore_text_sync(int hsync31) __attribute__((weak));
#endif
