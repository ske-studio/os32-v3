#include "gfx2_sw.h"
#include "kstring.h"

int gfx2_sw_hostdata(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    struct gfx2_fmt_info fmt;
    const GFX2_Op *op = ex->op;
    i32 x, y, minx = 0, miny = 0, maxx = 0, maxy = 0;
    int any = 0, rc;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (gfx2_fmt_info(ex->dv.fmt, &fmt) || !fmt.cpp)
        return OS32_ERR_INVAL;
    for (y = ex->clip.y; y < ex->clip.y + ex->clip.h; y++) {
        const u8 *row = ex->cpu + (u32)(y - op->dy) * ex->cpu_pitch;
        i32 count = 0;
        if (!(op->flags & GFX2_F_SRCKEY) && ex->clip.w > 0) {
            const struct gfx2_rect *r = &ex->clip;
            const u8 *src = row + (u32)(r->x - op->dx) * fmt.cpp;
            if (ex->dv.sync) {
                rc = gfx2_finish_span(ex, touched, r->x, y, r->w, r->w, src, fmt.cpp);
            } else {
                kmemcpy(gfx2_view_at(&ex->dv, r->x, y, fmt.cpp), src, r->w * fmt.cpp);
                *touched = (struct gfx2_rect){r->x, r->y, r->w, y - r->y + 1};
                rc = gfx2_put_run(ex, r->x, y, r->w);
            }
            if (rc) return rc;
            continue;
        }
        for (x = ex->clip.x; x < ex->clip.x + ex->clip.w; x++) {
            const u8 *src = row + (u32)(x - op->dx) * fmt.cpp;
            u32 pixel = gfx2_px_read(src, ex->dv.fmt);
            if (pixel >= op->skey.v && pixel <= op->skey.x) {
                rc = gfx2_put_run(ex, x - count, y, count);
                if (rc) return rc;
                count = 0;
                continue;
            }
            if (ex->dv.sync) {
                rc = gfx2_finish_span(ex, touched, x, y, 1, 1, src, fmt.cpp);
                if (rc) return rc;
                continue;
            }
            gfx2_px_write(gfx2_view_at(&ex->dv, x, y, fmt.cpp), ex->dv.fmt, pixel);
            if (!any) { minx = maxx = x; miny = maxy = y; any = 1; }
            else {
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
            *touched = (struct gfx2_rect){minx, miny, maxx - minx + 1, maxy - miny + 1};
            ++count;
        }
        rc = gfx2_put_run(ex, ex->clip.x + ex->clip.w - count, y, count);
        if (rc) return rc;
    }
    return 0;
}
