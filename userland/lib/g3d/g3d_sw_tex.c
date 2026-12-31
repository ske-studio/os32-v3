#include "g3d_int.h"
#include <string.h>

static u32 dim(u32 n, u32 level)
{
    return n >> level ? n >> level : 1;
}

int g3d_sw_texture(G3D *d, u32 unit)
{
    const GFX2_3dTexture *t = &d->tx[unit];
    if (t->min > 1 || t->mag > 1 || t->mip > 2) return OS32_ERR_INVAL;
    d->sw.need |= 1u << unit;
    return 0;
}

/* pitch は語の倍数とは限らない。行頭が揃わなくても CPU の語順で読む。 */
static u32 unpack(u32 fmt, const unsigned char *row, u32 x)
{
    if (fmt == GFX2_FMT_L8) return 0xff000000u | row[x] * 0x010101u;
    if (fmt == GFX2_FMT_XRGB8888 || fmt == GFX2_FMT_ARGB8888) {
        u32 v;
        __builtin_memcpy(&v, row + 4*x, 4);
        return fmt == GFX2_FMT_XRGB8888 ? v | 0xff000000u : v;
    }
    unsigned short v;
    __builtin_memcpy(&v, row + 2*x, 2);
    if (fmt == GFX2_FMT_ARGB4444) {
        u32 n = ((u32)(v & 0xf000) << 12) | ((v & 0xf00) << 8) |
                ((v & 0xf0) << 4) | (v & 15);
        return n * 17;
    }
    u32 a = fmt == GFX2_FMT_ARGB1555 && !(v & 0x8000) ? 0 : 255;
    u32 r = g3d_expand5(v >> (fmt == GFX2_FMT_RGB565 ? 11 : 10));
    u32 g = g3d_expand5(v >> 5);
    if (fmt == GFX2_FMT_RGB565) {
        g = (v >> 5) & 63;
        g = (g << 2) | (g >> 4);
    }
    return (a << 24) | (r << 16) | (g << 8) | g3d_expand5(v);
}

void g3d_sw_upload(G3D *d, struct g3d_obj *o, u32 level, const void *pixels, u32 pitch)
{
    u32 w = dim(o->spec.w, level), h = dim(o->spec.h, level);
    for (u32 y = 0; y < h; ++y) {
        const unsigned char *row = (const unsigned char *)pixels + y*pitch;
        for (u32 x = 0; x < w; ++x)
            o->level[level][y*w+x] = unpack(o->spec.fmt, row, x);
    }
}

int g3d_sw_mipmaps(G3D *d, u32 id)
{
    struct g3d_obj *o = &d->obj[id-1];
    for (u32 l = 1; l < o->spec.levels; ++l) {
        u32 w = dim(o->spec.w, l), h = dim(o->spec.h, l);
        u32 pitch = dim(o->spec.w, l-1);
        /* 長さ 1 の軸は同じ画素を 2 度足す。丸めも 2 点平均と同じ。 */
        u32 dx = pitch > 1, dy = dim(o->spec.h, l-1) > 1 ? pitch : 0;
        for (u32 y = 0; y < h; ++y) {
            for (u32 x = 0; x < w; ++x) {
                const u32 *p = o->level[l-1] + 2*(y*pitch+x);
                u32 color = 0;
                for (int k = 0; k < 32; k += 8) {
                    u32 sum = ((p[0] >> k) & 255) + ((p[dx] >> k) & 255) +
                              ((p[dy] >> k) & 255) + ((p[dy+dx] >> k) & 255);
                    color |= ((sum+2) >> 2) << k;
                }
                o->level[l][y*w+x] = color;
            }
        }
    }
    return 0;
}

int g3d_sw_lod(G3D *d, u32 unit, const G3D_TLV *a, const G3D_TLV *b, const G3D_TLV *c)
{
    const GFX2_3dTexture *t = &d->tx[unit];
    const GFX2_SurfaceSpec *s = &d->obj[t->sid-1].spec;
    float area = (b->x-a->x)*(c->y-a->y) - (c->x-a->x)*(b->y-a->y);
    float uv = unit ? (b->s2-a->s2)*(c->t2-a->t2) - (c->s2-a->s2)*(b->t2-a->t2)
                    : (b->s-a->s)*(c->t-a->t) - (c->s-a->s)*(b->t-a->t);
    float r = __builtin_fabsf(uv) * s->w * s->h / __builtin_fabsf(area);
    if (r <= 0) return 0;
    u32 bits;
    __builtin_memcpy(&bits, &r, 4);
    int e = (int)(bits >> 23) - 127, m = (bits >> 15) & 255;
    long long lod = ((e*256 + m) >> 1) + (long long)t->lod_bias;
    if (lod < t->lod_min) lod = t->lod_min;
    if (t->lod_max && lod > t->lod_max) lod = t->lod_max;
    u32 last = (s->levels-1)*256;
    return lod > last ? last : (u32)lod;
}

static int wrap(int i, int size, u32 mode)
{
    switch (mode) {
    case 0: return i & (size-1);
    case 1:
        i &= 2*size-1;
        return i < size ? i : 2*size-1-i;
    case 2: return i < 0 ? 0 : i >= size ? size-1 : i;
    default: return i < 0 || i >= size ? -1 : i;
    }
}

static u32 texel(const GFX2_3dTexture *t, const u32 *p, int w, int h, int x, int y)
{
    x = wrap(x, w, t->wrap_s);
    y = wrap(y, h, t->wrap_t);
    return x < 0 || y < 0 ? t->border : p[y*w+x];
}

static u32 mix(u32 a, u32 b, u32 f)
{
    return a*(256-f) + b*f;
}

struct mip_view { int w, h; const u32 *pixels; };

static u32 sample(const GFX2_3dTexture *t, const struct mip_view *m, int level,
                  int u, int v, u32 linear)
{
    int w = m->w, h = m->h;
    const u32 *p = m->pixels;
    u >>= level;
    v >>= level;
    int x = u >> 12, y = v >> 12;
    if (!linear) return texel(t, p, w, h, x, y);

    /* 半画素を引く前に整数部と小数部を分け、INT_MIN でも溢れさせない。 */
    x -= (u & 4095) < 2048;
    y -= (v & 4095) < 2048;
    u32 fx = ((u-2048u) >> 4) & 255, fy = ((v-2048u) >> 4) & 255;
    u32 a = texel(t, p, w, h, x, y), b = texel(t, p, w, h, x+1, y);
    u32 c = texel(t, p, w, h, x, y+1), e = texel(t, p, w, h, x+1, y+1);
    u32 color = 0;
    for (int k = 0; k < 32; k += 8) {
        u32 top = mix((a >> k) & 255, (b >> k) & 255, fx);
        u32 bottom = mix((c >> k) & 255, (e >> k) & 255, fx);
        color |= (mix(top, bottom, fy) >> 16) << k;
    }
    return color;
}

static int coord(float st, float w, u32 size)
{
    float v = st / w * size * 4096;
    return v >= 2147483648.0f ? 2147483647 : v <= -2147483648.0f ? -2147483647-1 : (int)v;
}

/* 両端が逆符号でも差の絶対値は u32 に収まる。 */
static u32 coord_step(int a, int b, u32 n)
{
    if (!n) return 0;
    return b >= a ? ((u32)b-a)/n : 0u-((u32)a-b)/n;
}

void g3d_sw_tex_span(G3D *d, u32 unit, const struct g3d_span *r, u32 *out)
{
    const GFX2_3dTexture *t = &d->tx[unit];
    const struct g3d_obj *o = &d->obj[t->sid-1];
    int lod = r->lod[unit];
    int level = t->mip == 0 ? 0 : (lod + (t->mip == 1 ? 128 : 0)) >> 8;
    u32 f = t->mip == 2 ? lod & 255 : 0, linear = lod ? t->min : t->mag;
    struct mip_view mip[2];
    for (int i = 0; i <= (f != 0); ++i) {
        int l = level+i;
        mip[i] = (struct mip_view){dim(o->spec.w, l), dim(o->spec.h, l), o->level[l]};
    }
    const float *st = r->st[unit], *step = r->dst[unit];
    int u = coord(st[0], r->w0, o->spec.w), v = coord(st[1], r->w0, o->spec.h);
    for (int i = 0; i < r->n; i += 16) {
        int end = i+16 < r->n ? i+16 : r->n-1;
        float w = r->w0 + end*r->dw;
        int ue = coord(st[0]+end*step[0], w, o->spec.w);
        int ve = coord(st[1]+end*step[1], w, o->spec.h);
        u32 du = coord_step(u, ue, end-i);
        u32 dv = coord_step(v, ve, end-i);
        for (int j = i; j <= end; ++j) {
            if (j == end) {
                u = ue;
                v = ve;
                if (end != r->n-1) break;
            }
            u32 a = sample(t, mip, level, u, v, linear);
            if (f) {
                u32 b = sample(t, mip+1, level+1, u, v, linear);
                u32 color = 0;
                for (int k = 0; k < 32; k += 8)
                    color |= (mix((a >> k) & 255, (b >> k) & 255, f) >> 8) << k;
                a = color;
            }
            out[j] = a;
            if (j < end) { u += du; v += dv; }
        }
        if (end == r->n-1) break;
    }
}
