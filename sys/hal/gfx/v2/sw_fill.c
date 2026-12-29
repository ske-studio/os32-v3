/* HAL v2 software solid fill. */
#include "gfx2_sw.h"
#include "kstring.h"

void gfx2_fill_row(u8 *p, i32 width, const u8 *pixel, u32 cpp)
{
    if (cpp == 1) {
        if (width == 1) *p = pixel[0];
        else kmemset(p, pixel[0], width);
    } else {
        i32 pairs = cpp == 2 ? width / 2 : width;
        for (i32 i = 0; i < pairs; ++i) __builtin_memcpy(p + i * 4, pixel, 4);
        if (cpp == 2 && (width & 1)) __builtin_memcpy(p + pairs * 4, pixel, 2);
    }
}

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
    gfx2_fill_pixel(pixel, ex->dv.fmt, fmt.cpp, ex->op->fg.v);
    if (ex->dv.sync) {
        i32 cap = GFX2_SW_ROW_BYTES / fmt.cpp;
        u8 *row = gfx2_sw_rowbuf[0];
        gfx2_fill_row(row, r->w < cap ? r->w : cap, pixel, fmt.cpp);
        for (i32 y = r->y; y < r->y + r->h; ++y) {
            for (i32 off = 0; off < r->w;) {
                i32 width = r->w - off;
                if (width > cap) width = cap;
                rc = gfx2_finish_span(ex, touched, r->x + off, y, width, width, row, fmt.cpp);
                if (rc) return rc;
                off += width;
            }
        }
        return 0;
    }
    for (i32 y = r->y; y < r->y + r->h; ++y) {
        gfx2_fill_row(gfx2_view_at(&ex->dv, r->x, y, fmt.cpp), r->w, pixel, fmt.cpp);
        rc = gfx2_put_run(ex, r->x, y, r->w);
        if (rc) return rc;
    }
    *touched = *r;
    return 0;
}
