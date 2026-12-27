#ifndef GFX_MONITOR_H
#define GFX_MONITOR_H
#include <stdbool.h>
#include "types.h"

struct gfx_monitor_range {
    u16 h_min_khz, h_max_khz, v_min_hz, v_max_hz;
    u32 pixclk_max_khz;
};
void gfx_monitor_configure(const char *, const char *, const char *);
const struct gfx_monitor_range *gfx_monitor_declared(void);

void gfx_edid_range(const u8 block[128], struct gfx_monitor_range *out);
int gfx_range_ok(const struct gfx_monitor_range *r, u32 khz, u32 ht, u32 vt);
void gfx_edid_name(const u8 block[128], char out[16]);

/* E-EDID tables 3.26–3.28. The strict base parser also checks each descriptor. */
static inline bool gfx_edid_descriptor(struct gfx_monitor_range *out, const u8 *p, u32 revision)
{
    u32 offsets = revision >= 4 ? p[4] : 0;
    u32 vmin = p[5] + ((offsets & 1) ? 255 : 0);
    u32 vmax = p[6] + ((offsets & 2) ? 255 : 0);
    u32 hmin = p[7] + ((offsets & 4) ? 255 : 0);
    u32 hmax = p[8] + ((offsets & 8) ? 255 : 0);
    if (!vmin || vmin > vmax || !hmin || hmin > hmax) return false;
    u32 max = p[9] * 10000U;
    if (revision >= 4 && p[10] == 4 && p[9]) {
        u32 extra = (p[12] >> 2) * 250U; /* CVT clock precision in kHz */
        if (extra >= max) return false;
        max -= extra;
    }
    *out = (struct gfx_monitor_range){hmin, hmax, vmin, vmax, max};
    return true;
}
#endif
