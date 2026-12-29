/* HAL v2 packed pixel formats. Pixel bytes are little endian on every CPU. */
#include "gfx2_fmt.h"
#include "os32_kapi_shared.h" /* OS32_ERR_* for both kernel and userland. */

static const struct gfx2_fmt_info *lookup(u32 fmt)
{
    static const struct gfx2_fmt_info formats[] = {
        {8, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0},
        {16, 2, 0, 0, 11, 5, 5, 6, 0, 5, 0, 0},
        {32, 4, 0, 0, 16, 8, 8, 8, 0, 8, 0, 0},
        {32, 4, 1, 0, 16, 8, 8, 8, 0, 8, 24, 8},
        {16, 2, 0, 0, 10, 5, 5, 5, 0, 5, 0, 0},
        {16, 2, 1, 0, 10, 5, 5, 5, 0, 5, 15, 1},
        {8, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 8},
        {8, 1, 0, 0, 0, 8, 0, 8, 0, 8, 0, 0},
        {16, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
        {16, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    };
    if (fmt < GFX2_FMT_INDEX8 || fmt > GFX2_FMT_UYVY) return NULL;
    return &formats[fmt - GFX2_FMT_INDEX8];
}

int gfx2_fmt_info(u32 fmt, struct gfx2_fmt_info *o)
{
    const struct gfx2_fmt_info *f = lookup(fmt);
    if (!f || !o) return OS32_ERR_INVAL;
    *o = *f;
    return 0;
}

/* Fixed-size copies allow unaligned pixels without aliasing a byte buffer. */
static inline u16 pixel_le16(u16 v)
{
    return __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? v : __builtin_bswap16(v);
}

static inline u32 pixel_le32(u32 v)
{
    return __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? v : __builtin_bswap32(v);
}

u32 gfx2_px_read(const u8 *p, u32 fmt)
{
    const struct gfx2_fmt_info *f = lookup(fmt);
    if (!f) return 0;
    if (f->cpp == 1) return *p;
    if (f->cpp == 2) {
        u16 v;
        __builtin_memcpy(&v, p, sizeof v);
        return pixel_le16(v);
    }
    u32 v;
    __builtin_memcpy(&v, p, sizeof v);
    return pixel_le32(v);
}

void gfx2_px_write(u8 *p, u32 fmt, u32 v)
{
    const struct gfx2_fmt_info *f = lookup(fmt);
    if (!f) return;
    if (f->cpp == 1) {
        *p = (u8)v;
    } else if (f->cpp == 2) {
        u16 word = pixel_le16((u16)v);
        __builtin_memcpy(p, &word, sizeof word);
    } else {
        v = pixel_le32(v);
        __builtin_memcpy(p, &v, sizeof v);
    }
}

static u32 expand(u32 v, u32 bits)
{
    if (bits == 5) return (v << 3) | (v >> 2);
    if (bits == 6) return (v << 2) | (v >> 4);
    if (bits == 1) return v ? 255 : 0;
    return v;
}

static u32 channel(u32 v, u32 shift, u32 bits)
{
    return bits ? expand((v >> shift) & ((1u << bits) - 1), bits) : 0;
}

u32 gfx2_to_argb(u32 fmt, u32 v, const u32 *pal256)
{
    const struct gfx2_fmt_info *f = lookup(fmt);
    u32 a, r, g, b;
    if (!f) return 0;
    if (f->cpp == 4) return f->has_alpha ? v : v | 0xff000000u;
    if (fmt == GFX2_FMT_INDEX8) return 0xff000000u | (pal256[v & 255] & 0xffffffu);
    if (fmt == GFX2_FMT_YUY2 || fmt == GFX2_FMT_UYVY) return 0;
    a = f->has_alpha ? channel(v, f->as, f->ab) : 255;
    r = channel(v, f->rs, f->rb); g = channel(v, f->gs, f->gb); b = channel(v, f->bs, f->bb);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

int gfx2_from_argb(u32 fmt, u32 argb, u32 *v)
{
    const struct gfx2_fmt_info *f = lookup(fmt);
    u32 r, g, b, a;
    if (!f || !v) return OS32_ERR_INVAL;
    if (f->cpp == 4) {
        *v = f->has_alpha ? argb : argb | 0xff000000u;
        return 0;
    }
    if (fmt == GFX2_FMT_INDEX8 || fmt == GFX2_FMT_YUY2 || fmt == GFX2_FMT_UYVY)
        return OS32_ERR_NOSYS;
    r = (argb >> 16) & 255; g = (argb >> 8) & 255; b = argb & 255; a = argb >> 24;
    if (fmt == GFX2_FMT_L8) { *v = r; return 0; }
    *v = (f->rb ? (r >> (8 - f->rb)) << f->rs : 0) |
         (f->gb ? (g >> (8 - f->gb)) << f->gs : 0) |
         (f->bb ? (b >> (8 - f->bb)) << f->bs : 0) |
         (f->ab ? (a >> (8 - f->ab)) << f->as : 0);
    if (fmt == GFX2_FMT_XRGB1555) *v |= 0x8000u;
    return 0;
}

static u32 clamp8(int x)
{
    return x < 0 ? 0 : x > 255 ? 255 : (u32)x;
}

u32 gfx2_yuv_argb(u8 y, u8 u, u8 v)
{
    int c = (int)y - 16, d = (int)u - 128, e = (int)v - 128;
    u32 r = clamp8((298 * c + 409 * e + 128) >> 8);
    u32 g = clamp8((298 * c - 100 * d - 208 * e + 128) >> 8);
    u32 b = clamp8((298 * c + 516 * d + 128) >> 8);
    return 0xff000000u | (r << 16) | (g << 8) | b;
}

u32 gfx2_div255(u32 t)
{
    t += 128;
    return (t + (t >> 8)) >> 8;
}
