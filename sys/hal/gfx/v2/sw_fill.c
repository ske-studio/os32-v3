/* HAL v2 software solid fill. */
#include "gfx2_sw.h"
#include "kstring.h"

int gfx2_sw_fill(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const struct gfx2_rect *r = &ex->clip;
    struct gfx2_fmt_info fmt;
    int rc;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (r->w <= 0 || r->h <= 0) return 0;
    rc = gfx2_fmt_info(ex->dv.fmt, &fmt);
    if (rc) return rc;
    /* submit routes patterns and other ROPs separately. Encode once in
     * surface byte order, including on big-endian CPUs. */
    u8 pixel[4];
    gfx2_px_write(pixel, ex->dv.fmt, ex->op->fg.v);
    for (i32 y = r->y; y < r->y + r->h; ++y) {
        if (ex->dv.sync) {
            for (i32 x = r->x; x < r->x + r->w; ++x) {
                rc = gfx2_finish_span(ex, touched, x, y, 1, 1, pixel, fmt.cpp);
                if (rc) return rc;
            }
            continue;
        }
        u8 *p = gfx2_view_at(&ex->dv, r->x, y, fmt.cpp);
        if (fmt.cpp == 1) {
            kmemset(p, pixel[0], r->w);
        } else if (fmt.cpp == 2) {
            for (i32 i = 0; i < r->w; ++i) __builtin_memcpy(p + i * 2, pixel, 2);
        } else {
            for (i32 i = 0; i < r->w; ++i) __builtin_memcpy(p + i * 4, pixel, 4);
        }
        rc = gfx2_put_run(ex, r->x, y, r->w);
        if (rc) return rc;
    }
    if (!ex->dv.sync) *touched = *r;
    return 0;
}
