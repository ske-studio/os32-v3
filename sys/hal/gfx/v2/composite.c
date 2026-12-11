#include "gfx2_sw.h"
#include "os32_gfx2_ext2d.h"

static int read_pixel(const struct gfx2_view *v, i32 x, i32 y, u32 cpp, u32 *raw)
{
    u8 pixel[4];
    const u8 *p;
    if (v->sync) {
        int rc = gfxsync_read_rows(v->sync, x, y, 1, 1, pixel, cpp);
        if (rc) return rc;
        p = pixel;
    } else p = gfx2_view_at(v, x, y, cpp);
    *raw = gfx2_px_read(p, v->fmt);
    return 0;
}

static u32 premul_clamp(u32 color)
{
    u32 a = color >> 24, result = a << 24;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        u32 c = (color >> shift) & 255;
        result |= (c < a ? c : a) << shift;
    }
    return result;
}

/* Keep rule selection out of the component loop so it shares one blend body. */
static __attribute__((noinline))
void blend_factors(u32 rule, u32 a, u32 b, u32 *fs, u32 *fd)
{
    gfx2_px_factors(rule, a, b, fs, fd);
}

static int blend(u32 rule, u32 src, u32 coverage, u32 dst, u32 *out)
{
    u32 result = 0, contribution = 0;
    for (unsigned shift = 0; shift <= 24; shift += 8) {
        u32 k = (coverage >> shift) & 255;
        u32 s = gfx2_div255(((src >> shift) & 255) * k);
        u32 a = gfx2_div255((src >> 24) * k);
        u32 fs, fd;
        blend_factors(rule, a, dst >> 24, &fs, &fd);
        u32 c = gfx2_div255(s * fs) + gfx2_div255(((dst >> shift) & 255) * fd);
        result |= (c < 255 ? c : 255) << shift;
        contribution |= s | a;
    }
    *out = result;
    return rule != GFX2_RULE_OVER || contribution;
}

int gfx2_run_composite(const struct gfx2_ext_exec *r, struct gfx2_rect *touched)
{
    const struct gfx2_exec *e = &r->ex;
    const GFX2_Composite *c = (const GFX2_Composite *)r->cmd;
    struct gfx2_fmt_info df, sf = {0}, mf = {0};
    *touched = (struct gfx2_rect){0};
    if (c->rule == GFX2_RULE_DST) return 0;
    if (gfx2_fmt_info(e->dv.fmt, &df) || (e->src && gfx2_fmt_info(e->sv.fmt, &sf)) ||
        (r->aux && gfx2_fmt_info(r->av.fmt, &mf))) return OS32_ERR_INVAL;
    for (i32 y = e->clip.y; y < e->clip.y + e->clip.h; ++y) {
        for (i32 left = e->clip.x; left < e->clip.x + e->clip.w;) {
            i32 n = e->clip.x + e->clip.w - left;
            if ((u32)n > GFX2_SW_ROW_BYTES / df.cpp) n = GFX2_SW_ROW_BYTES / df.cpp;
            u8 *row = e->dv.sync ? gfx2_sw_rowbuf[0] : gfx2_view_at(&e->dv, left, y, df.cpp);
            int read_dst = c->rule != GFX2_RULE_CLEAR && c->rule != GFX2_RULE_SRC;
            int rc;
            if (read_dst && e->dv.sync) {
                rc = gfxsync_read_rows(e->dv.sync, left, y, n, 1, row, n * df.cpp);
                if (rc) return rc;
            }
            i32 count = 0;
            for (i32 i = 0; i < n; ++i) {
                u32 src = c->solid, coverage = ~0u, dst = 0, out;
                i32 x = left + i;
                if (e->src) {
                    rc = read_pixel(&e->sv, (x - c->dx) + c->sx, (y - c->dy) + c->sy, sf.cpp, &src);
                    if (rc) return rc;
                    src = premul_clamp(gfx2_to_argb(e->sv.fmt, src, e->pal));
                }
                if (r->aux) {
                    rc = read_pixel(&r->av, (x - c->dx) + c->mx, (y - c->dy) + c->my, mf.cpp, &coverage);
                    if (rc) return rc;
                    if (c->mask_kind == GFX2_MASK_A8) coverage *= 0x01010101u;
                }
                u8 *p = row + i * df.cpp;
                if (read_dst) dst = premul_clamp(gfx2_to_argb(e->dv.fmt, gfx2_px_read(p, e->dv.fmt), e->pal));
                if (!blend(c->rule, src, coverage, dst, &out)) {
                    rc = gfx2_finish_span(e, touched, left, y, i, count, row, df.cpp);
                    if (rc) return rc;
                    count = 0;
                    continue;
                }
                if (df.has_alpha) out = premul_clamp(out);
                if (e->dv.fmt == GFX2_FMT_ARGB1555 && !(out >> 31)) out = 0;
                rc = gfx2_pack_dst(e, out, &out);
                if (rc) return rc;
                gfx2_px_write(p, e->dv.fmt, out);
                ++count;
            }
            rc = gfx2_finish_span(e, touched, left, y, n, count, row, df.cpp);
            if (rc) return rc;
            left += n;
        }
    }
    return 0;
}
