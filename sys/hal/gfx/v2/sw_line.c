/* HAL v2 software line: rasterize before clipping, excluding the endpoint. */
#include "gfx2_sw.h"

int gfx2_sw_line_masked(const struct gfx2_exec *ex, struct gfx2_rect *touched, u32 mask)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_view *v = &ex->dv;
    struct gfx2_fmt_info info;
    i32 x = op->dx, y = op->dy;
    struct gfx2_px_line line = gfx2_px_line_init(op->sx - x, op->sy - y);
    int rc;
    i32 run_left = 0, run_y = 0, count = 0;

    touched->x = touched->y = touched->w = touched->h = 0;
    if (ex->clip.w <= 0 || ex->clip.h <= 0)
        return 0;
    rc = gfx2_fmt_info(v->fmt, &info);
    if (rc) return rc;
    for (i32 n = 0; n < line.major; ++n) {
        if (x >= ex->clip.x && y >= ex->clip.y &&
            x - ex->clip.x < ex->clip.w && y - ex->clip.y < ex->clip.h) {
            u8 *p;
            u32 d, result;
            if (v->sync) {
                p = gfx2_sw_rowbuf[0];
                rc = gfxsync_read_rows(v->sync, (u32)x, (u32)y, 1, 1, p, info.cpp);
                if (rc) return rc;
            } else {
                p = gfx2_view_at(v, x, y, info.cpp);
            }
            d = gfx2_px_read(p, v->fmt);
            result = gfx2_px_rop3(op->fg.v, 0, d, op->rop);
            gfx2_px_write(p, v->fmt, (result & mask) | (d & ~mask));
            if (v->sync) {
                rc = gfxsync_write_rows(v->sync, (u32)x, (u32)y, 1, 1, p, info.cpp);
                if (rc) return rc;
                rc = gfx2_put_run(ex, x, y, 1);
                if (rc) return rc;
            } else if (ex->runs) {
                if (!count) { run_left = x; run_y = y; }
                if (x < run_left) run_left = x;
                ++count;
            }
            if (!touched->w) {
                touched->x = x; touched->y = y; touched->w = touched->h = 1;
            } else {
                i32 right = touched->x + touched->w, bottom = touched->y + touched->h;
                if (x < touched->x) touched->x = x;
                if (y < touched->y) touched->y = y;
                if (x >= right) right = x + 1;
                if (y >= bottom) bottom = y + 1;
                touched->w = right - touched->x; touched->h = bottom - touched->y;
            }
        }
        gfx2_px_step(&line, &x, &y);
        if (count && (y != run_y || x < ex->clip.x || x >= ex->clip.x + ex->clip.w)) {
            rc = gfx2_put_run(ex, run_left, run_y, count);
            if (rc) return rc;
            count = 0;
        }
    }
    return gfx2_put_run(ex, run_left, run_y, count);
}

int gfx2_sw_line(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    return gfx2_sw_line_masked(ex, touched, ~0u);
}
