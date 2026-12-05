/* HAL_V2_DESIGN U1: ARGB to the destination's raw pixel value. */
#include "os32gfx2u.h"
#include "os32_gfx2_draw.h"
#include "sys/hal/gfx/v2/gfx2_fmt.h"

int gx_pack_n(u32 fmt, GXColor color, const u32 *pal256, u32 n, u32 *out)
{
    u32 argb = color.value;
    if (!out) return OS32_ERR_INVAL;
    if (color.kind == GX_COLOR_INDEX) {
        if (argb >= n) return OS32_ERR_INVAL;
        if (fmt == GFX2_FMT_INDEX8) {
            *out = argb;
            return 0;
        }
        if (!pal256) return OS32_ERR_INVAL;
        argb = pal256[argb] | 0xff000000u;
    } else if (color.kind != GX_COLOR_ARGB) return OS32_ERR_INVAL;
    u32 best = 0, best_distance = ~0u;
    int r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;

    if (fmt != GFX2_FMT_INDEX8) return gfx2_from_argb(fmt, argb, out);
    if (!pal256 || (n != 16 && n != 256)) return OS32_ERR_INVAL;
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
    *out = best;
    return 0;
}

int gfx2_color_pack(u32 fmt, u32 argb, const u32 *pal256, u32 *out)
{
    return gx_pack_n(fmt, (GXColor){GX_COLOR_ARGB, argb}, pal256, 256, out);
}
