/* HAL v2 software keyed COPY. Inputs have been checked by submit. */
#include "gfx2_sw.h"

int gfx2_sw_ckey(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const GFX2_Op *op = ex->op;
    struct gfx2_fmt_info sf, df;
    i32 x, y, start, end, step;
    int rc;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if (ex->clip.w <= 0 || ex->clip.h <= 0) return 0;
    if (gfx2_fmt_info(ex->sv.fmt, &sf) || gfx2_fmt_info(ex->dv.fmt, &df))
        return OS32_ERR_INVAL;
    u32 cap = GFX2_SW_ROW_BYTES / (sf.cpp > df.cpp ? sf.cpp : df.cpp);
    start = ex->clip.y;
    end = start + ex->clip.h;
    step = 1;
    if (ex->plan.descending) {
        start = end - 1;
        end = ex->clip.y - 1;
        step = -1;
    }
    for (y = start; y != end; y += step) {
        for (i32 pos = 0; pos < ex->clip.w;) {
            u32 width = (u32)(ex->clip.w - pos);
            if (width > cap) width = cap;
            i32 left = ex->clip.x + (ex->plan.descending ?
                ex->clip.w - pos - (i32)width : pos);
            u32 sx = (u32)(op->sx + left - op->dx);
            u32 sy = (u32)(op->sy + y - op->dy);
            u32 dx = (u32)left;
            u32 sb = width * sf.cpp, db = width * df.cpp;
            u8 *s = gfx2_sw_rowbuf[0], *d = gfx2_sw_rowbuf[1];
            if (ex->sv.sync) {
                rc = gfxsync_read_rows(ex->sv.sync, sx, sy, width, 1, s, sb);
                if (rc) return rc;
            } else {
                const u8 *p = gfx2_view_at(&ex->sv, sx, sy, sf.cpp);
                for (u32 i = 0; i < sb; ++i) s[i] = p[i];
            }
            if (ex->dv.sync) {
                if (op->flags & GFX2_F_DSTKEY) {
                    rc = gfxsync_read_rows(ex->dv.sync, dx, (u32)y, width, 1, d, db);
                    if (rc) return rc;
                }
            } else {
                d = gfx2_view_at(&ex->dv, dx, y, df.cpp);
            }
            i32 count = 0;
            for (x = 0; x < (i32)width; ++x) {
                u32 sv = gfx2_px_read(s + (u32)x * sf.cpp, ex->sv.fmt);
                u32 dv = (op->flags & GFX2_F_DSTKEY) ? gfx2_px_read(d + (u32)x * df.cpp, ex->dv.fmt) : 0;
                u32 pattern;
                u32 out = sv;
                if (!gfx2_pattern_pixel(ex, left + x, y, &pattern) ||
                    ((op->flags & GFX2_F_SRCKEY) && sv >= op->skey.v && sv <= op->skey.x) ||
                    ((op->flags & GFX2_F_DSTKEY) && !(dv >= op->dkey.v && dv <= op->dkey.x))) {
                    rc = gfx2_finish_span(ex, touched, left, y, x, count, d, df.cpp);
                    if (rc) return rc;
                    count = 0;
                    continue;
                }
                if (ex->sv.fmt != ex->dv.fmt) {
                    rc = gfx2_convert_src(ex, sv, &out);
                    if (rc) return rc;
                }
                gfx2_px_write(d + (u32)x * df.cpp, ex->dv.fmt, out);
                ++count;
            }
            rc = gfx2_finish_span(ex, touched, left, y, width, count, d, df.cpp);
            if (rc) return rc;
            pos += (i32)width;
        }
    }
    return 0;
}
