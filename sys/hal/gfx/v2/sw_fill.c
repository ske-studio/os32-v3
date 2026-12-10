/* HAL v2 software solid fill. */
#include "gfx2_sw.h"

int gfx2_sw_fill(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const struct gfx2_rect *r = &ex->clip;
    struct gfx2_fmt_info fmt;
    int rc;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (r->w <= 0 || r->h <= 0) return 0;
    rc = gfx2_fmt_info(ex->dv.fmt, &fmt);
    if (rc) return rc;
    for (i32 y = r->y; y < r->y + r->h; ++y) {
        for (i32 x = r->x; x < r->x + r->w; ++x) {
            if (ex->dv.sync) {
                u8 pixel[4];
                gfx2_px_write(pixel, ex->dv.fmt, ex->op->fg.v);
                rc = gfx2_finish_span(ex, touched, x, y, 1, 1, pixel, fmt.cpp);
                if (rc) return rc;
            } else {
                u8 *p = gfx2_view_at(&ex->dv, x, y, fmt.cpp);
                gfx2_px_write(p, ex->dv.fmt, ex->op->fg.v);
            }
        }
        if (!ex->dv.sync) {
            rc = gfx2_put_run(ex, r->x, y, r->w);
            if (rc) return rc;
        }
    }
    if (!ex->dv.sync) *touched = *r;
    return 0;
}
