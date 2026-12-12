/* Integer pixel operations shared by the HAL and the drawing library. */
#ifndef OS32_GFX2_PIXEL_H
#define OS32_GFX2_PIXEL_H
#include "types.h"

static inline u32 gfx2_px_default_color(u32 i)
{
    u32 level = i < 8 ? 119 : i < 16 ? 255 : 0;
    return ((i & 2 ? level : 0) << 16) | ((i & 4 ? level : 0) << 8) |
           (i & 1 ? level : 0);
}

static inline u32 gfx2_px_quantize(u32 argb, const u32 *pal256, u32 n)
{
    u32 best = 0, best_distance = ~0u;
    int r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;

    for (u32 i = 0; i < n; i++) {
        int dr = r - (int)((pal256[i] >> 16) & 255);
        int dg = g - (int)((pal256[i] >> 8) & 255);
        int db = b - (int)(pal256[i] & 255);
        u32 distance = (u32)(dr * dr + dg * dg + db * db);
        if (distance < best_distance) {
            best_distance = distance;
            best = i;
        }
    }
    return best;
}

static inline u32 gfx2_px_rop3(u32 p, u32 s, u32 d, u32 rop)
{
    u32 out = 0;
    for (u32 i = 0; i < 8; ++i) {
        u32 mask = (i & 4 ? p : ~p) & (i & 2 ? s : ~s) & (i & 1 ? d : ~d);
        if (rop & (1u << i)) out |= mask;
    }
    return out;
}

/* Porter-Duff factors in command rule order, with 255 representing one. */
static inline void gfx2_px_factors(u32 rule, u32 a, u32 b, u32 *fs, u32 *fd)
{
    switch (rule) {
    case 0: *fs = 0;       *fd = 0;       break;
    case 1: *fs = 255;     *fd = 0;       break;
    case 2: *fs = 0;       *fd = 255;     break;
    case 3: *fs = 255;     *fd = 255 - a; break;
    case 4: *fs = 255 - b; *fd = 255;     break;
    case 5: *fs = b;       *fd = 0;       break;
    case 6: *fs = 0;       *fd = a;       break;
    case 7: *fs = 255 - b; *fd = 0;       break;
    case 8: *fs = 0;       *fd = 255 - a; break;
    case 9: *fs = b;       *fd = 255 - a; break;
    case 10: *fs = 255 - b; *fd = a;       break;
    case 11: *fs = 255 - b; *fd = 255 - a; break;
    default: *fs = 255;    *fd = 255;     break; /* Add */
    }
}

/* Offsets from the clipped origin. Reverse the same grid, short tail included. */
struct gfx2_px_tile { i32 x, y, w, h; };

static inline int gfx2_px_next(u32 w, u32 h, u32 tw, u32 th, int reverse,
                               u32 *index, struct gfx2_px_tile *tile)
{
    u32 cols = (w + tw - 1) / tw, rows = (h + th - 1) / th;
    if (*index >= cols * rows) return 0;
    u32 i = reverse ? cols * rows - 1 - *index : *index;
    ++*index;
    u32 x = i % cols * tw, y = i / cols * th;
    *tile = (struct gfx2_px_tile){x, y, w - x < tw ? w - x : tw, h - y < th ? h - y : th};
    return 1;
}

static inline u32 gfx2_px_center(u32 v, int filter)
{
    return filter ? (v < 32768 ? 0 : v - 32768) : v;
}

/* Split off the integral part before shifting to avoid a 64-bit division. */
static inline u32 gfx2_px_position(u32 i, u32 src, u32 dst, int filter)
{
    u32 n = i * src, rem = 2 * (n % dst) + src;
    u32 v = ((n / dst + rem / (2 * dst)) << 16) +
            ((rem % (2 * dst)) << 15) / dst;
    return gfx2_px_center(v, filter);
}

static inline u32 gfx2_px_nearest(u32 i, u32 src, u32 dst)
{
    return gfx2_px_position(i, src, dst, 0) >> 16;
}

static inline i32 gfx2_px_span(u32 i, u32 n, u32 src, u32 dst, int filter, i32 *start)
{
    *start = gfx2_px_position(i, src, dst, filter) >> 16;
    u32 last = gfx2_px_position(i + n - 1, src, dst, filter) >> 16;
    if (filter && last + 1 < src) ++last;
    return last + 1 - *start;
}

/* GX: i < dst <= INT_MAX, src <= 65535. Divide (2i+1)*(src<<15)
 * one bit at a time. Carry after each step so r never exceeds 2*dst-2. */
static inline u32 gfx2_px_position_wide(u32 i, u32 src, u32 dst, int filter)
{
    if (dst <= 65535) return gfx2_px_position(i, src, dst, filter);
    u32 p = 2u * i + 1u;
    u32 whole = p >= dst, part = p - whole * dst;
    u32 v = 0, r = 0;
    for (int k = 15; k >= -15; --k) {
        v += v;
        r += r;
        if (r >= dst) { r -= dst; ++v; }
        if (k >= 0 && ((src >> k) & 1u)) {
            v += whole;
            r += part;
            if (r >= dst) { r -= dst; ++v; }
        }
    }
    return gfx2_px_center(v, filter);
}

static inline i32 gfx2_px_span_wide(u32 i, u32 n, u32 src, u32 dst, int filter, i32 *start)
{
    if (dst <= 65535) return gfx2_px_span(i, n, src, dst, filter, start);
    *start = gfx2_px_position_wide(i, src, dst, filter) >> 16;
    u32 last = gfx2_px_position_wide(i + n - 1, src, dst, filter) >> 16;
    if (filter && last + 1 < src) ++last;
    return last + 1 - *start;
}

static inline u32 gfx2_px_blend(u32 a, u32 b, u32 w)
{
    u32 out = 0, shift;
    for (shift = 0; shift < 32; shift += 8) {
        u32 av = (a >> shift) & 255u, bv = (b >> shift) & 255u;
        out |= ((av * (256u - w) + bv * w + 128u) >> 8) << shift;
    }
    return out;
}

static inline u32 gfx2_px_bilinear(u32 a, u32 b, u32 c, u32 d, u32 fx, u32 fy)
{
    u32 w = (fx >> 8) & 255;
    return gfx2_px_blend(gfx2_px_blend(a, b, w), gfx2_px_blend(c, d, w), (fy >> 8) & 255);
}

u32 gfx2_div255(u32 t);

static inline u32 gfx2_px_over(u32 s, u32 d, u32 opacity)
{
    u32 inv = 255 - gfx2_div255((s >> 24) * opacity), result = 0;
    for (int k = 0; k < 32; k += 8) {
        u32 c = gfx2_div255(((s >> k) & 255) * opacity) + gfx2_div255(((d >> k) & 255) * inv);
        result |= (c > 255 ? 255 : c) << k;
    }
    return result;
}

struct gfx2_px_line { i32 sx, sy, major, minor, error, xmajor; };

static inline struct gfx2_px_line gfx2_px_line_init(i32 dx, i32 dy)
{
    i32 sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    dx *= sx;
    dy *= sy;
    i32 major = dx >= dy ? dx : dy, minor = dx >= dy ? dy : dx;
    return (struct gfx2_px_line){sx, sy, major, minor, 2 * minor - major, dx >= dy};
}

static inline void gfx2_px_step(struct gfx2_px_line *l, i32 *x, i32 *y)
{
    if (l->error > 0) {
        if (l->xmajor) *y += l->sy; else *x += l->sx;
        l->error -= 2 * l->major;
    }
    if (l->xmajor) *x += l->sx; else *y += l->sy;
    l->error += 2 * l->minor;
}

#endif
