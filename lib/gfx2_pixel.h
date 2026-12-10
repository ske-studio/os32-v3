/* Integer pixel operations shared by the HAL and the drawing library. */
#ifndef OS32_GFX2_PIXEL_H
#define OS32_GFX2_PIXEL_H
#include "types.h"

static inline u32 gfx2_px_default_color(u32 i)
{
    u32 level = i < 8 ? 119 : i < 16 ? 255 : 0;
    return ((i & 2 ? level : 0) << 16) | ((i & 4 ? level : 0) << 8) |
           (i & 1 ? level : 0);
}

static inline u32 gfx2_px_quantize(u32 argb, const u32 *pal256, u32 n)
{
    u32 best = 0, best_distance = ~0u;
    int r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;

    for (u32 i = 0; i < n; i++) {
        int dr = r - (int)((pal256[i] >> 16) & 255);
        int dg = g - (int)((pal256[i] >> 8) & 255);
        int db = b - (int)(pal256[i] & 255);
        u32 distance = (u32)(dr * dr + dg * dg + db * db);
        if (distance < best_distance) {
            best_distance = distance;
            best = i;
        }
    }
    return best;
}

static inline u32 gfx2_px_rop3(u32 p, u32 s, u32 d, u32 rop)
{
    u32 out = 0;
    for (u32 i = 0; i < 8; ++i) {
        u32 mask = (i & 4 ? p : ~p) & (i & 2 ? s : ~s) & (i & 1 ? d : ~d);
        if (rop & (1u << i)) out |= mask;
    }
    return out;
}

/* Porter-Duff factors in command rule order, with 255 representing one. */
static inline void gfx2_px_factors(u32 rule, u32 a, u32 b, u32 *fs, u32 *fd)
{
    switch (rule) {
    case 0: *fs = 0;       *fd = 0;       break;
    case 1: *fs = 255;     *fd = 0;       break;
    case 2: *fs = 0;       *fd = 255;     break;
    case 3: *fs = 255;     *fd = 255 - a; break;
    case 4: *fs = 255 - b; *fd = 255;     break;
    case 5: *fs = b;       *fd = 0;       break;
    case 6: *fs = 0;       *fd = a;       break;
    case 7: *fs = 255 - b; *fd = 0;       break;
    case 8: *fs = 0;       *fd = 255 - a; break;
    case 9: *fs = b;       *fd = 255 - a; break;
    case 10: *fs = 255 - b; *fd = a;       break;
    case 11: *fs = 255 - b; *fd = 255 - a; break;
    default: *fs = 255;    *fd = 255;     break; /* Add */
    }
}

#endif
