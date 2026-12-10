/* Software ROP4: mask selects the foreground or background ROP3. */
#include "gfx2_sw.h"

static int row_read(const struct gfx2_view *v, u32 x, u32 y, u32 w,
                    u32 cpp, u8 *buf)
{
    u32 i, n = w * cpp;
    if (v->sync)
        return gfxsync_read_rows(v->sync, x, y, w, 1, buf, n);
    for (i = 0; i < n; ++i)
        buf[i] = gfx2_view_at(v, x, y, cpp)[i];
    return 0;
}

int gfx2_sw_rop4(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_rect *c = &ex->clip;
    struct gfx2_fmt_info si, di;
    i32 row, step, end, x;
    int rc;
    u32 sx, sy;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (c->w <= 0 || c->h <= 0)
        return 0;
    if (gfx2_fmt_info(ex->sv.fmt, &si) || gfx2_fmt_info(ex->dv.fmt, &di) ||
        !si.cpp || !di.cpp)
        return OS32_ERR_INVAL;
    sx = (u32)(op->sx + c->x - op->dx);
    sy = (u32)(op->sy + c->y - op->dy);
    row = 0; step = 1; end = c->h;
    if (ex->plan.descending) {
        row = c->h - 1; step = -1; end = -1;
    }
    for (; row != end; row += step) {
        u32 y = (u32)(c->y + row);
        const u8 *mask = ex->cpu + (u32)(c->y + row - op->dy) * ex->cpu_pitch;
        u32 cap = GFX2_SW_ROW_BYTES / (si.cpp > di.cpp ? si.cpp : di.cpp);
        for (u32 pos = 0; pos < (u32)c->w;) {
            u32 width = (u32)c->w - pos;
            if (width > cap) width = cap;
            u32 off = ex->plan.descending ? (u32)c->w - pos - width : pos;
            rc = row_read(&ex->sv, sx + off, sy + (u32)row, width, si.cpp, gfx2_sw_rowbuf[0]);
            if (rc) return rc;
            i32 left = c->x + (i32)off, count = 0;
            u8 *d;
            if (ex->dv.sync) {
                d = gfx2_sw_rowbuf[1];
                rc = row_read(&ex->dv, left, y, width, di.cpp, d);
                if (rc) return rc;
            } else d = gfx2_view_at(&ex->dv, left, y, di.cpp);
            for (x = 0; x < (i32)width; ++x) {
                u32 px = (u32)(c->x + (i32)off + x), p = (u32)op->fg.v;
                u32 bit = (u32)(c->x + (i32)off + x - op->dx);
                u8 rop = (mask[bit >> 3] & (0x80u >> (bit & 7))) ?
                         (u8)op->rop : (u8)(op->rop >> 8);
                if (!gfx2_pattern_pixel(ex, px, y, &p)) {
                    rc = gfx2_finish_span(ex, touched, left, y, x, count, d, di.cpp);
                    if (rc) return rc;
                    count = 0;
                    continue;
                }
                u32 src = gfx2_px_read(&gfx2_sw_rowbuf[0][(u32)x * si.cpp], ex->sv.fmt);
                rc = gfx2_convert_src(ex, src, &src);
                if (rc) return rc;
                u8 *dst = d + (u32)x * di.cpp;
                gfx2_px_write(dst, ex->dv.fmt, gfx2_px_rop3(p, src, gfx2_px_read(dst, ex->dv.fmt), rop));
                ++count;
            }
            rc = gfx2_finish_span(ex, touched, left, y, width, count, d, di.cpp);
            if (rc) return rc;
            pos += width;
        }
    }
    return 0;
}
