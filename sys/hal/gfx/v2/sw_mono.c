/* HAL v2 software monochrome expansion.  Inputs are validated by submit. */
#include "gfx2_sw.h"

static inline bool mono_bit(const u8 *bits, u32 bit)
{
    return bits[bit / 8] & (0x80u >> (bit & 7));
}

/* Publish adjacent colors together. Even a failed PUT covers pixels
 * already written to the view. */
static inline int mono_put(const struct gfx2_exec *ex, struct gfx2_rect *touched,
                           i32 x, i32 y, i32 width)
{
    if (!width) return 0;
    gfx2_touch_run(touched, x, y, width);
    return gfx2_put_run(ex, x, y, width);
}

int gfx2_sw_mono(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_rect *clip = &ex->clip;
    struct gfx2_fmt_info fmt;
    int rc;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (clip->w <= 0 || clip->h <= 0) return 0;
    rc = gfx2_fmt_info(ex->dv.fmt, &fmt);
    if (rc) return rc;

    bool transparent = (op->bg.x & GFX2_CX_TRANSPARENT) != 0;
    u8 pixel[2][4];
    gfx2_fill_pixel(pixel[1], ex->dv.fmt, fmt.cpp, op->fg.v);
    if (!transparent) gfx2_fill_pixel(pixel[0], ex->dv.fmt, fmt.cpp, op->bg.v);
    i32 cap = GFX2_SW_ROW_BYTES / fmt.cpp;
    i32 right = clip->x + clip->w;
    for (i32 y = clip->y; y < clip->y + clip->h; y++) {
        const u8 *bits = ex->cpu + (u32)(y - op->dy) * ex->cpu_pitch;
        i32 start = clip->x;
        for (i32 x = clip->x; x < right;) {
            u32 bit = (u32)(x - op->dx);
            bool set = mono_bit(bits, bit);
            i32 left = x++;
            while (x < right && mono_bit(bits, ++bit) == set) ++x;
            if (!set && transparent) {
                if (!ex->dv.sync) {
                    rc = mono_put(ex, touched, start, y, left - start);
                    if (rc) return rc;
                }
                start = x;
                continue;
            }
            i32 width = x - left;
            if (ex->dv.sync) {
                u8 *row = gfx2_sw_rowbuf[0];
                gfx2_fill_row(row, width < cap ? width : cap, pixel[set], fmt.cpp);
                while (width) {
                    i32 n = width < cap ? width : cap;
                    rc = gfx2_finish_span(ex, touched, left, y, n, n, row, fmt.cpp);
                    if (rc) return rc;
                    left += n;
                    width -= n;
                }
            } else {
                u8 *dst = gfx2_view_at(&ex->dv, left, y, fmt.cpp);
                gfx2_fill_row(dst, width, pixel[set], fmt.cpp);
            }
        }
        if (!ex->dv.sync) {
            rc = mono_put(ex, touched, start, y, right - start);
            if (rc) return rc;
        }
    }
    return 0;
}
