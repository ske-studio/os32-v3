/* HAL v2 software stretch: coordinates refer to the unclipped destination. */
#include "gfx2_sw.h"
#include "kstring.h"
#include "os32_kapi_shared.h"

/* Pair boundaries are absolute, even when the clip starts at the second luma. */
static bool paired(u32 fmt)
{
    return fmt == GFX2_FMT_YUY2 || fmt == GFX2_FMT_UYVY;
}

static u32 unpack(const struct gfx2_view *v, const u8 *p, u32 x, u32 *raw)
{
    if (v->fmt == GFX2_FMT_YUY2)
        return gfx2_yuv_argb(p[(x & 1u) ? 2 : 0], p[1], p[3]);
    if (v->fmt == GFX2_FMT_UYVY)
        return gfx2_yuv_argb(p[(x & 1u) ? 3 : 1], p[0], p[2]);
    *raw = gfx2_px_read(p, v->fmt);
    return gfx2_to_argb(v->fmt, *raw, v->pal);
}

struct stretch_span {
    i32 left, width, first, samples;
    u32 offset; /* first pixel within a packed pair */
    u32 step, rem, error, denom;
};

static struct stretch_span span_at(const struct gfx2_exec *ex, i32 left, u32 scpp, u32 dcpp)
{
    const GFX2_Op *op = ex->op;
    bool filter = op->flags & GFX2_F_FILTER;
    u32 ix = left - op->dx;
    i32 width = ex->clip.x + ex->clip.w - left;
    u32 capacity = GFX2_SW_ROW_BYTES / (filter ? 2 : 1);
    if (ex->plan.route != ROUTE_BAND && (u32)width > GFX2_SW_ROW_BYTES / dcpp)
        width = GFX2_SW_ROW_BYTES / dcpp;
    i32 first, samples;
    u32 offset = 0;
    for (;;) {
        samples = gfx2_px_span(ix, width, op->sw, op->dw, filter, &first);
        first += op->sx;
        if (paired(ex->sv.fmt)) {
            i32 end = (first + samples + 1) & ~1;
            offset = first & 1;
            first &= ~1;
            samples = end - first;
        }
        if (!ex->sv.sync || samples * scpp <= capacity) break;
        width /= 2;
    }
    /* floor((2*ix+1)*sw / (2*dw)). Split ix*sw first to fit in u32. */
    u32 denom = 2u * op->dw;
    u32 error = (2 * (ix * op->sw % op->dw) + op->sw) % denom;
    return (struct stretch_span){
        .left = left, .width = width, .first = first, .samples = samples, .offset = offset,
        .step = op->sw / op->dw, .rem = 2u * (op->sw % op->dw), .error = error, .denom = denom
    };
}

static u32 row_color(const struct gfx2_view *v, const u8 *row, u32 x, u32 cpp)
{
    u32 raw;
    u32 start = paired(v->fmt) ? x & ~1u : x;
    return unpack(v, row + start * cpp, x, &raw);
}

static int scale_row(const struct gfx2_exec *ex, const struct stretch_span *s,
                     const u8 *src, const u8 *next, u8 *dst, u32 scpp, u32 dcpp, u32 fy)
{
    const GFX2_Op *op = ex->op;
    u32 ix = s->left - op->dx;
    u32 x = s->offset;
    u32 error = s->error;
    bool copy = !next && gfx2_same_format(ex);
    for (i32 i = 0; i < s->width; ++i, dst += dcpp) {
        if (copy) {
            const u8 *p = src + x * scpp;
            if (scpp == 1) *dst = *p;
            else if (scpp == 2) __builtin_memcpy(dst, p, 2);
            else __builtin_memcpy(dst, p, 4);
        } else {
            u32 color, value;
            if (next) {
                u32 fx = gfx2_px_position(ix + i, op->sw, op->dw, 1);
                u32 a = fx >> 16, b = a + 1 < op->sw ? a + 1 : a;
                a += op->sx - s->first;
                b += op->sx - s->first;
                color = gfx2_px_bilinear(row_color(&ex->sv, src, a, scpp),
                                         row_color(&ex->sv, src, b, scpp),
                                         row_color(&ex->sv, next, a, scpp),
                                         row_color(&ex->sv, next, b, scpp), fx, fy);
            } else {
                color = row_color(&ex->sv, src, x, scpp);
            }
            int rc = gfx2_pack_dst(ex, color, &value);
            if (rc) return rc;
            gfx2_px_write(dst, ex->dv.fmt, value);
        }
        x += s->step;
        error += s->rem;
        if (error >= s->denom) {
            error -= s->denom;
            ++x;
        }
    }
    return 0;
}

static int stretch_rows(const struct gfx2_exec *ex, struct gfx2_rect *touched, u32 scpp, u32 dcpp)
{
    const GFX2_Op *op = ex->op;
    bool filter = op->flags & GFX2_F_FILTER;
    bool band = ex->plan.route == ROUTE_BAND;
    /* Repeated rows reuse the completed one. Only a band tile is known to be RAM:
     * other rows are built in the row buffer so card memory is never read back. */
    for (i32 left = ex->clip.x; left < ex->clip.x + ex->clip.w;) {
        struct stretch_span s = span_at(ex, left, scpp, dcpp);
        i32 previous = -1;
        u8 *ready = NULL;
        for (i32 y = ex->clip.y; y < ex->clip.y + ex->clip.h; ++y) {
            u32 fy = gfx2_px_position(y - op->dy, op->sh, op->dh, filter);
            i32 sy = op->sy + (fy >> 16);
            u8 *dst = ex->dv.sync ? NULL : gfx2_view_at(&ex->dv, left, y, dcpp);
            u8 *row = band ? dst : gfx2_sw_rowbuf[1];
            if (!filter && previous == sy) {
                if (band) kmemcpy(dst, ready, s.width * dcpp);
            } else {
                const u8 *rows[2] = {NULL, NULL};
                u32 n = filter && (fy >> 16) + 1 < op->sh ? 2 : 1;
                for (u32 j = 0; j < n; ++j) {
                    if (ex->sv.sync) {
                        u8 *buf = gfx2_sw_rowbuf[0] + j * (GFX2_SW_ROW_BYTES / 2);
                        int rc = gfxsync_read_rows(ex->sv.sync, s.first, sy + j, s.samples, 1,
                                                   buf, s.samples * scpp);
                        if (rc) return rc;
                        rows[j] = buf;
                    } else rows[j] = gfx2_view_at(&ex->sv, s.first, sy + j, scpp);
                }
                if (filter && n == 1) rows[1] = rows[0];
                int rc = scale_row(ex, &s, rows[0], rows[1], row, scpp, dcpp, fy);
                if (rc) return rc;
                ready = row;
                previous = sy;
            }
            if (!band && dst) kmemcpy(dst, row, s.width * dcpp);
            int rc = gfx2_finish_span(ex, touched, left, y, s.width, s.width, row, dcpp);
            if (rc) return rc;
        }
        left += s.width;
    }
    return 0;
}

static int sample(const struct gfx2_view *v, u32 x, u32 y, u32 cpp, u32 *raw, u32 *argb)
{
    u8 bytes[4];
    const u8 *p;
    u32 start = x, width = 1, n = cpp;
    int rc;
    if (paired(v->fmt)) {
        start = x & ~1u; width = 2; n = 4;
    }
    if (v->sync) {
        rc = gfxsync_read_rows(v->sync, start, y, width, 1, bytes, n);
        if (rc) return rc;
        p = bytes;
    } else {
        p = gfx2_view_at(v, start, y, cpp);
    }
    *argb = unpack(v, p, x, raw);
    return 0;
}

int gfx2_sw_stretch(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    const GFX2_Op *op = ex->op;
    struct gfx2_fmt_info sf, df;
    i32 x, y;
    int rc;
    if (gfx2_fmt_info(ex->sv.fmt, &sf) || gfx2_fmt_info(ex->dv.fmt, &df)) return OS32_ERR_INVAL;
    *touched = (struct gfx2_rect){0};
    if (!(op->flags & (GFX2_F_PAT | GFX2_F_SRCKEY | GFX2_F_DSTKEY)))
        return stretch_rows(ex, touched, sf.cpp, df.cpp);
    for (y = ex->clip.y; y < ex->clip.y + ex->clip.h; ++y) {
        i32 count = 0;
        for (x = ex->clip.x; x < ex->clip.x + ex->clip.w; ++x) {
            u32 ix = (u32)(x - op->dx), iy = (u32)(y - op->dy);
            u32 sx, sy, raw = 0, color = 0, value;
            u8 bytes[4];
            u32 pattern;
            int skip = !gfx2_pattern_pixel(ex, x, y, &pattern);
            if (!skip && (!(op->flags & GFX2_F_FILTER) || (op->flags & GFX2_F_SRCKEY))) {
                sx = op->sx + gfx2_px_nearest(ix, op->sw, op->dw);
                sy = op->sy + gfx2_px_nearest(iy, op->sh, op->dh);
                rc = sample(&ex->sv, sx, sy, sf.cpp, &raw, &color); if (rc) return rc;
                skip = (op->flags & GFX2_F_SRCKEY) && raw >= op->skey.v && raw <= op->skey.x;
            }
            if (!skip && (op->flags & GFX2_F_DSTKEY)) {
                const u8 *dst;
                if (ex->dv.sync) {
                    rc = gfxsync_read_rows(ex->dv.sync, x, y, 1, 1, bytes, df.cpp);
                    if (rc) return rc;
                    dst = bytes;
                } else dst = gfx2_view_at(&ex->dv, x, y, df.cpp);
                u32 d = gfx2_px_read(dst, ex->dv.fmt);
                skip = d < op->dkey.v || d > op->dkey.x;
            }
            if (skip) {
                rc = gfx2_put_run(ex, x - count, y, count);
                if (rc) return rc;
                count = 0;
                continue;
            }
            if (op->flags & GFX2_F_FILTER) {
                u32 fx = gfx2_px_position(ix, op->sw, op->dw, 1), fy = gfx2_px_position(iy, op->sh, op->dh, 1);
                u32 x0 = fx >> 16, y0 = fy >> 16, x1, y1, a, b, c, d;
                if (x0 >= op->sw) x0 = op->sw - 1;
                if (y0 >= op->sh) y0 = op->sh - 1;
                x1 = x0 + 1 < op->sw ? x0 + 1 : x0;
                y1 = y0 + 1 < op->sh ? y0 + 1 : y0;
                rc = sample(&ex->sv, op->sx + x0, op->sy + y0, sf.cpp, &raw, &a); if (rc) return rc;
                rc = sample(&ex->sv, op->sx + x1, op->sy + y0, sf.cpp, &raw, &b); if (rc) return rc;
                rc = sample(&ex->sv, op->sx + x0, op->sy + y1, sf.cpp, &raw, &c); if (rc) return rc;
                rc = sample(&ex->sv, op->sx + x1, op->sy + y1, sf.cpp, &raw, &d); if (rc) return rc;
                color = gfx2_px_bilinear(a, b, c, d, fx, fy);
            }
            if (!(op->flags & GFX2_F_FILTER) && gfx2_same_format(ex)) value = raw;
            else { rc = gfx2_pack_dst(ex, color, &value); if (rc) return rc; }
            if (ex->dv.sync) {
                gfx2_px_write(bytes, ex->dv.fmt, value);
                rc = gfx2_finish_span(ex, touched, x, y, 1, 1, bytes, df.cpp);
                if (rc) return rc;
                continue;
            }
            gfx2_px_write(gfx2_view_at(&ex->dv, x, y, df.cpp), ex->dv.fmt, value);
            ++count;
            if (!touched->h) *touched = (struct gfx2_rect){x, y, 1, 1};
            else {
                i32 right = touched->x + touched->w;
                if (x < touched->x) touched->x = x;
                if (x >= right) right = x + 1;
                touched->w = right - touched->x;
                touched->h = y + 1 - touched->y;
            }
        }
        rc = gfx2_put_run(ex, x - count, y, count);
        if (rc) return rc;
    }
    return 0;
}
