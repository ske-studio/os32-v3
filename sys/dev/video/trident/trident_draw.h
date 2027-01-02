#ifndef TRIDENT_DRAW_H
#define TRIDENT_DRAW_H
#include "trident.h"
#include "sys/hal/gfx/v2/gfx2_int.h"

struct tri_draw {
    struct trident_device *device;
    struct layer_head *layers;
    struct tri_surface surface;
    struct gfx2_surf ram;
    u32 mode_id;
    u32 cursor_mode, cursor_colors;
    struct tri_vram_block block;
    struct tri_surface v;
    struct GfxSyncCtx *vsync;
    struct tri_vram_block mirror_block;
    struct tri_surface mirror;
    struct GfxSyncCtx *mirror_sync;
    struct { u16 l, r; } stale[];
};

#endif
