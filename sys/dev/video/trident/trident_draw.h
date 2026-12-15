#ifndef TRIDENT_DRAW_H
#define TRIDENT_DRAW_H
#include "trident.h"
#include "sys/hal/gfx/v2/gfx2_int.h"

struct tri_draw {
    struct trident_device *device;
    struct layer_head *layers;
    struct tri_surface surface;
    struct gfx2_surf ram;
};

#endif
