#ifndef HAL_PC98_DISPLAY_H
#define HAL_PC98_DISPLAY_H
#include "pc98_display_abi.h"

#define PC98_ROW_MAX GFX_RASTER_MAX_ENTRIES
struct pc98_color {
    u16 line;
    u8 pal_idx, r, g, b;
};
struct pc98_table {
    int count;
    struct pc98_color entries[PC98_ROW_MAX];
};

struct gfx2_binding;
struct GfxBackend;
struct pc98_display_ops {
    const struct GfxBackend *backend;
    int (*supported)(struct gfx2_binding *);
    int (*run)(u32 op, const PC98Args *args);
    void (*stop)(void);
};
extern const struct pc98_display_ops pc98_display_provider;
void pc98_display_stop(void);
#endif
