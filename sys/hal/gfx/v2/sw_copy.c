/* HAL v2 software SRCCOPY. Inputs and clipping are validated by submit. */
#include "gfx2_sw.h"

int gfx2_sw_copy(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_view *sv = &ex->sv, *dv = &ex->dv;
    struct gfx2_fmt_info fmt;
    i32 sx = op->sx + ex->clip.x - op->dx;
    i32 sy = op->sy + ex->clip.y - op->dy;
    i32 row, end, step;
    u32 bytes, i;
    int rc;

    if (!gfx2_same_format(ex)) return gfx2_sw_ckey(ex, touched);
    *touched = (struct gfx2_rect){0};
    if (ex->clip.w <= 0 || ex->clip.h <= 0) return 0;
    rc = gfx2_fmt_info(sv->fmt, &fmt);
    if (rc) return rc;
    u32 cap = GFX2_SW_ROW_BYTES / fmt.cpp;
    row = 0; end = ex->clip.h; step = 1;
    if (ex->plan.descending) {
        row = ex->clip.h - 1; end = -1; step = -1;
    }
    for (; row != end; row += step) {
        for (u32 pos = 0; pos < (u32)ex->clip.w;) {
            u32 width = (u32)ex->clip.w - pos;
            if (width > cap) width = cap;
            u32 off = ex->plan.descending ?
                (u32)ex->clip.w - pos - width : pos;
            i32 x = ex->clip.x + off, y = ex->clip.y + row;
            bytes = width * fmt.cpp;
            const u8 *src;
            u8 *dst;
            if (sv->sync) {
                rc = gfxsync_read_rows(sv->sync, (u32)sx + off, (u32)(sy + row),
                                       width, 1, gfx2_sw_rowbuf[0], bytes);
                if (rc) return rc;
                src = gfx2_sw_rowbuf[0];
            } else {
                src = gfx2_view_at(sv, sx + off, sy + row, fmt.cpp);
            }
            if (dv->sync) {
                /* Snapshot a direct source before invoking the destination writer. */
                if (!sv->sync) {
                    for (i = 0; i < bytes; i++) gfx2_sw_rowbuf[0][i] = src[i];
                    src = gfx2_sw_rowbuf[0];
                }
            } else {
                dst = gfx2_view_at(dv, x, y, fmt.cpp);
                if (ex->plan.descending && !sv->sync) {
                    for (i = bytes; i > 0; i--) dst[i - 1] = src[i - 1];
                } else {
                    for (i = 0; i < bytes; i++) dst[i] = src[i];
                }
            }
            rc = gfx2_finish_span(ex, touched, x, y, width, width, src, fmt.cpp);
            if (rc) return rc;
            pos += width;
        }
    }
    return 0;
}
