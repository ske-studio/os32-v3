/* Software ROP3 for FILL and COPY; inputs and clipping are checked by submit. */
#include "gfx2_sw.h"

int gfx2_sw_rop_rows(const struct gfx2_exec *ex, struct gfx2_rect *touched, bool masked)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_rect r = ex->clip;
    struct gfx2_fmt_info df, sf;
    int copy = op->op == GFX2_OP_COPY;
    int reverse = copy && ex->plan.descending;
    int rc;
    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (r.w <= 0 || r.h <= 0) return 0;
    rc = gfx2_fmt_info(ex->dv.fmt, &df);
    if (rc) return rc;
    if (copy) {
        rc = gfx2_fmt_info(ex->sv.fmt, &sf);
        if (rc) return rc;
    }
    u32 cap = GFX2_SW_ROW_BYTES / (copy && sf.cpp > df.cpp ? sf.cpp : df.cpp);
    for (i32 row = 0; row < r.h; ++row) {
        i32 y = r.y + (reverse ? r.h - 1 - row : row);
        for (u32 pos = 0; pos < (u32)r.w;) {
            u32 n = (u32)r.w - pos;
            if (n > cap) n = cap;
            u32 off = reverse ? (u32)r.w - pos - n : pos;
            i32 left = r.x + (i32)off;
            u32 sx = (u32)(op->sx + left - op->dx);
            u32 sy = (u32)(op->sy + y - op->dy);
            u8 *d = ex->dv.sync ? gfx2_sw_rowbuf[0] : gfx2_view_at(&ex->dv, left, y, df.cpp);
            u8 *s = 0;
            if (ex->dv.sync) {
                rc = gfxsync_read_rows(ex->dv.sync, left, y, n, 1, d, n * df.cpp);
                if (rc) return rc;
            }
            if (copy) {
                s = gfx2_sw_rowbuf[1];
                if (ex->sv.sync) {
                    rc = gfxsync_read_rows(ex->sv.sync, sx, sy, n, 1, s, n * sf.cpp);
                    if (rc) return rc;
                } else {
                    const u8 *src = gfx2_view_at(&ex->sv, sx, sy, sf.cpp);
                    for (u32 i = 0; i < n * sf.cpp; ++i) s[i] = src[i];
                }
            }
            i32 count = 0;
            for (i32 x = 0; x < (i32)n; ++x) {
                u32 p;
                if (!gfx2_pattern_pixel(ex, left + x, y, &p)) goto skip;
                u32 old = gfx2_px_read(d + x * df.cpp, ex->dv.fmt);
                u32 src = copy ? gfx2_px_read(s + x * sf.cpp, ex->sv.fmt) : 0;
                if (masked) {
                    if (((op->flags & GFX2_F_SRCKEY) && src >= op->skey.v && src <= op->skey.x) ||
                        ((op->flags & GFX2_F_DSTKEY) && (old < op->dkey.v || old > op->dkey.x)))
                        goto skip;
                } else if (copy) {
                    rc = gfx2_convert_src(ex, src, &src);
                    if (rc) return rc;
                }
                u32 value = gfx2_px_rop3(p, src, old, op->rop);
                if (masked) value = (value & ex->planemask) | (old & ~ex->planemask);
                gfx2_px_write(d + x * df.cpp, ex->dv.fmt, value);
                ++count;
                continue;
            skip:
                rc = gfx2_finish_span(ex, touched, left, y, x, count, d, df.cpp);
                if (rc) return rc;
                count = 0;
            }
            rc = gfx2_finish_span(ex, touched, left, y, n, count, d, df.cpp);
            if (rc) return rc;
            pos += n;
        }
    }
    return 0;
}

int gfx2_sw_rop(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    return gfx2_sw_rop_rows(ex, touched, false);
}
