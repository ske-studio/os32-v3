#ifndef GFX_MONITOR_H
#define GFX_MONITOR_H
#include "types.h"

struct gfx_monitor_range {
    u16 h_min_khz, h_max_khz, v_min_hz, v_max_hz;
    u32 pixclk_max_khz;
};
void gfx_monitor_configure(const char *, const char *, const char *);
const struct gfx_monitor_range *gfx_monitor_declared(void);
#endif
