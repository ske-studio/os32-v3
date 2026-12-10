/* HAL v2 premultiplied source-over, HAL_V2_DESIGN section 3-3. */
#include "gfx2_sw.h"

static u32 alpha_component(u32 s, u32 d, u32 ca, u32 inv)
{
    return gfx2_div255(s * ca) + gfx2_div255(d * inv);
}

static u32 nearest(u32 i, u32 sw, u32 dw)
{
    u32 n = i * sw;
    return n / dw + ((n % dw) * 2u + sw) / (2u * dw);
}

int gfx2_sw_alpha(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const GFX2_Op *op = ex->op;
    struct gfx2_fmt_info sf, df;
    i32 x, y;
    u32 ca = op->fg.x & 255u;
    int rc;

    *touched = (struct gfx2_rect){0, 0, 0, 0};
    if ((op->flags & GFX2_F_FILTER) || !op->dw || !op->dh ||
        gfx2_fmt_info(ex->sv.fmt, &sf) || gfx2_fmt_info(ex->dv.fmt, &df))
        return OS32_ERR_INVAL;
    if (ex->clip.w <= 0 || ex->clip.h <= 0) return 0;
    for (y = ex->clip.y; y < ex->clip.y + ex->clip.h; y++) {
        u32 sy = (u32)op->sy + nearest((u32)(y - op->dy), op->sh, op->dh);
        for (i32 left = ex->clip.x; left < ex->clip.x + ex->clip.w;) {
            i32 width = ex->clip.x + ex->clip.w - left;
            if ((u32)width > GFX2_SW_ROW_BYTES / df.cpp) width = GFX2_SW_ROW_BYTES / df.cpp;
            u32 first = nearest((u32)(left - op->dx), op->sw, op->dw);
            u32 samples;
            for (;;) {
                samples = nearest((u32)(left + width - 1 - op->dx), op->sw, op->dw) - first + 1;
                if (!ex->sv.sync || samples <= GFX2_SW_ROW_BYTES / sf.cpp) break;
                width /= 2;
            }
            const u8 *src;
            u8 *dst;
            if (ex->sv.sync) {
                rc = gfxsync_read_rows(ex->sv.sync, op->sx + first, sy, samples, 1, gfx2_sw_rowbuf[0], samples * sf.cpp);
                if (rc) return rc;
                src = gfx2_sw_rowbuf[0];
            } else src = gfx2_view_at(&ex->sv, op->sx + first, sy, sf.cpp);
            if (ex->dv.sync) {
                rc = gfxsync_read_rows(ex->dv.sync, left, y, width, 1, gfx2_sw_rowbuf[1], width * df.cpp);
                if (rc) return rc;
                dst = gfx2_sw_rowbuf[1];
            } else dst = gfx2_view_at(&ex->dv, left, y, df.cpp);
            for (x = left; x < left + width; x++) {
                u32 sx = nearest((u32)(x - op->dx), op->sw, op->dw);
                u8 *dp = dst + (u32)(x - left) * df.cpp;
                u32 s = gfx2_to_argb(ex->sv.fmt, gfx2_px_read(src + (sx - first) * sf.cpp, ex->sv.fmt), ex->sv.pal);
                u32 d = gfx2_to_argb(ex->dv.fmt, gfx2_px_read(dp, ex->dv.fmt), ex->dv.pal);
                u32 a = (op->flags & GFX2_F_ALPHA_PIXEL) ? s >> 24 : 255u;
                u32 inv = 255u - gfx2_div255(a * ca);
                u32 out = 0, raw, shift;
                for (shift = 0; shift < 32; shift += 8) {
                    u32 sc = shift == 24 ? a : (s >> shift) & 255u;
                    u32 c = alpha_component(sc, (d >> shift) & 255u, ca, inv);
                    if (c > 255u) c = 255u;
                    out |= c << shift;
                }
                rc = gfx2_pack_dst(ex, out, &raw);
                if (rc) return rc;
                gfx2_px_write(dp, ex->dv.fmt, raw);
            }
            if (ex->dv.sync) {
                rc = gfxsync_write_rows(ex->dv.sync, left, y, width, 1, dst, width * df.cpp);
                if (rc) return rc;
            }
            rc = gfx2_put_run(ex, left, y, width);
            if (rc) return rc;
            left += width;
        }
    }
    *touched = ex->clip;
    return 0;
}
