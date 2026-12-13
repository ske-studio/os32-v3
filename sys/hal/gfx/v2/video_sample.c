/* GFX_LIB2_D4 §2. Sample in frame coordinates, interpolate in RGB. */
#include "video.h"
#include "gfx2_fmt.h"
#include "lib/gfx2_pixel.h"

static const u8 *plane(const struct caller_access *caller, const struct video_read_view *v,
                       u32 p, u32 row, u32 off, u8 *buf, u32 len)
{
    if (v->snapshot[0]) return v->snapshot[p] + row * v->pitch[p] + off;
    video_bytes(caller, &v->live[p], 0, row, off, buf, len);
    return buf;
}

static u32 tap(const struct caller_access *caller, const struct video_read_view *v,
               u32 x, u32 y)
{
    u8 buf[4];
    if (v->fmt <= GFX2_VIDEO_FMT_UYVY) {
        const u8 *p = plane(caller, v, 0, y, x / 2 * 4, buf, 4);
        if (v->fmt == GFX2_VIDEO_FMT_YUY2)
            return gfx2_yuv_argb(p[2 * (x & 1)], p[1], p[3]);
        return gfx2_yuv_argb(p[2 * (x & 1) + 1], p[0], p[2]);
    }
    u8 luma = *plane(caller, v, 0, y, x, buf, 1);
    if (v->fmt == GFX2_VIDEO_FMT_NV12) {
        const u8 *uv = plane(caller, v, 1, y / 2, x / 2 * 2, buf, 2);
        return gfx2_yuv_argb(luma, uv[0], uv[1]);
    }
    u32 u = v->fmt == GFX2_VIDEO_FMT_YV12 ? 2 : 1;
    u8 cb = *plane(caller, v, u, y / 2, x / 2, buf, 1);
    u8 cr = *plane(caller, v, 3 - u, y / 2, x / 2, buf, 1);
    return gfx2_yuv_argb(luma, cb, cr);
}

struct axis {
    int pos[4], weight[4], count, shift;
};

static void axis_init(struct axis *a, u32 filter, int start, u32 i, u32 n, u32 m)
{
    if (filter <= GFX2_VIDEO_FILTER_NEAREST) {
        a->pos[0] = start + (filter ? gfx2_px_nearest(i, n, m) : i);
        a->count = 1;
        return;
    }
    u32 q = gfx2_px_position(i, n, m, 1);
    if (q > ((n - 1) << 16)) q = (n - 1) << 16;
    int k = q >> 16, t = (q >> 8) & 255;
    if (filter == GFX2_VIDEO_FILTER_BICUBIC) {
        /* Catmull-Rom with denominator 2 * 256^3. */
        int t1 = t * 65536, t2 = t * t * 256, t3 = t * t * t;
        a->weight[0] = -t1 + 2*t2 - t3;
        a->weight[1] = (1 << 25) - 5*t2 + 3*t3;
        a->weight[2] = t1 + 4*t2 - 3*t3;
        a->weight[3] = -t2 + t3;
        a->count = 4;
        a->shift = 25;
        k--;
    } else {
        a->weight[0] = 256 - t;
        a->weight[1] = t;
        a->count = 2;
        a->shift = 8;
    }
    for (int j = 0; j < a->count; j++, k++)
        a->pos[j] = start + (k < 0 ? 0 : k >= (int)n ? (int)n - 1 : k);
}

static int rounded(long long sum, int shift)
{
    /* Arithmetic right shift gives floor even for negative cubic lobes. */
    return (sum + (1LL << (shift - 1))) >> shift;
}

static int clamp8(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static u32 interpolate(const struct caller_access *caller, const struct video_read_view *v,
                       const struct axis *x, const struct axis *y)
{
    if (x->count == 1) return tap(caller, v, x->pos[0], y->pos[0]);
    long long vertical[3] = {0};
    for (int j = 0; j < y->count; j++) {
        long long horizontal[3] = {0};
        for (int i = 0; i < x->count; i++) {
            u32 pixel = tap(caller, v, x->pos[i], y->pos[j]);
            for (int c = 0; c < 3; c++)
                horizontal[c] += (long long)x->weight[i] * ((pixel >> (8*c)) & 255);
        }
        for (int c = 0; c < 3; c++)
            vertical[c] += (long long)y->weight[j] * rounded(horizontal[c], x->shift);
    }
    u32 pixel = 0xff000000u;
    for (int c = 0; c < 3; c++)
        pixel |= clamp8(rounded(vertical[c], y->shift)) << (8*c);
    return pixel;
}

static u32 correct(u32 pixel, const int *m)
{
    int r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
    u32 out = 0xff000000u;
    for (int shift = 16; shift >= 0; shift -= 8, m += 4)
        out |= clamp8(rounded(m[0]*r + m[1]*g + m[2]*b + m[3], 8)) << shift;
    return out;
}

int video_sample_row(const struct caller_access *caller, const struct video_read_view *src,
                     const GFX2_VideoBlit *b, i32 x, i32 y, u32 count, u32 *argb)
{
    struct axis ax, ay;
    u32 first = x - b->target.x;
    axis_init(&ay, b->filter, b->src.y, y - b->target.y, b->src.h, b->target.h);
    for (u32 i = 0; i < count; i++) {
        axis_init(&ax, b->filter, b->src.x, first + i, b->src.w, b->target.w);
        u32 pixel = interpolate(caller, src, &ax, &ay);
        argb[i] = b->correct ? correct(pixel, b->matrix) : pixel;
    }
    return 0;
}
