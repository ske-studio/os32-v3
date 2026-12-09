#ifndef OS32_CIRRUS_DRAW_H
#define OS32_CIRRUS_DRAW_H
#include "sys/hal/gfx/v2/draw_bind.h"
#include "wab_glue.h"

#define CIRRUS_WIDTH 640
#define CIRRUS_HEIGHT 480
#define CIRRUS_PITCH CIRRUS_WIDTH
#define CIRRUS_SURFACE_SIZE ((u32)CIRRUS_PITCH * CIRRUS_HEIGHT)
#define CIRRUS_VIS_OFF 0UL
#define CIRRUS_CLIENT_OFF CIRRUS_SURFACE_SIZE
#define CIRRUS_PATTERN_OFF (CIRRUS_SURFACE_SIZE * 2UL)
#define CIRRUS_PATTERN_LEN 8
#define CIRRUS_DRAW_OFF (CIRRUS_PATTERN_OFF + CIRRUS_PATTERN_LEN)

struct cirrus_display {
    WabGlue *glue;
    u8 *front;
};
extern struct cirrus_display cirrus_display;
extern const struct native_ops cirrus_native_ops;
int cirrus_apply_palette(void *provider, u32 first, u32 count, const u32 *rgb);
void cirrus_draw_release(void *ctx);
#endif
