#include "g3d_int.h"

static int g3d_floor(float v)
{
    int i = (int)v;
    return i - (v < (float)i);
}

static int g3d_ceil(float v) { return -g3d_floor(-v); }
static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }
static float clamp_z(float z) { return z < 0 ? 0 : z > 1 ? 1 : z; }

static void intersect(int *lo, int *hi, int start, u32 length)
{
    if (*lo < start) *lo = start;
    if (start < *hi && length < (u32)*hi - (u32)start)
        *hi = (int)((u32)start + length);
}

static int bounds(G3D *d, int draw)
{
    struct g3d_sw *s = &d->sw;
    GFX2_3dRaster *r = &d->rs;
    s->rx0 = s->ry0 = 0;
    s->rx1 = d->w;
    s->ry1 = d->h;
    if (draw && r->vw) {
        intersect(&s->rx0, &s->rx1, r->vx, r->vw);
        intersect(&s->ry0, &s->ry1, r->vy, r->vh);
    }
    if (r->flags & GFX2_RS_SCISSOR) {
        intersect(&s->rx0, &s->rx1, r->sx, r->sw);
        intersect(&s->ry0, &s->ry1, r->sy, r->sh);
    }
    return s->rx0 < s->rx1 && s->ry0 < s->ry1;
}

static unsigned short rgb565(u32 c)
{
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
}

int g3d_sw_clear(G3D *d, u32 mask, u32 argb, u32 depth, u32 stencil)
{
    struct g3d_sw *s = &d->sw;
    if (!bounds(d, 0)) return 0;
    u32 cm = ((mask & 16) ? 0xff0000 : 0) | ((mask & 32) ? 0xff00 : 0) |
             ((mask & 64) ? 0xff : 0);
    u32 zm = ((mask & 1) ? 0xffffff00 : 0) | ((mask & 2) ? 255 : 0);
    u32 zs = ((depth << 8) | stencil) & zm;
    int n = s->rx1-s->rx0;
    int narrow = d->fmt == GFX2_FMT_RGB565;
    u32 keep = narrow ? g3d_le16(~rgb565(cm)) : g3d_le32(~cm);
    u32 value = narrow ? g3d_le16(rgb565(argb & cm)) : g3d_le32(0xff000000 | (argb & cm));
    for (int y = s->ry0; y < s->ry1; ++y) {
        unsigned char *row = s->color + y*s->pitch;
        if (cm && narrow) {
            unsigned short *p = (unsigned short *)row + s->rx0;
            for (int i = 0; i < n; ++i) p[i] = (p[i] & keep) | value;
        } else if (cm) {
            u32 *p = (u32 *)row + s->rx0;
            for (int i = 0; i < n; ++i) p[i] = (p[i] & keep) | value;
        }
        if (!zm) continue;
        u32 offset = y*d->w + s->rx0;
        if (d->zfmt == GFX2_FMT_Z16) {
            unsigned short *p = (unsigned short *)s->depth + offset;
            for (int i = 0; i < n; ++i) p[i] = depth;
        } else {
            u32 *p = (u32 *)s->depth + offset;
            for (int i = 0; i < n; ++i) p[i] = (p[i] & ~zm) | zs;
        }
    }
    return 0;
}

static int compare(u32 func, u32 a, u32 b)
{
    return (func & (a < b ? 1 : a == b ? 2 : 4)) != 0;
}

static u32 stencil_op(const GFX2_3dStencil *st, u32 op, u32 old)
{
    u32 v = old, mask = st->wmask & 255;
    switch (op) {
    case 1: v = 0; break;
    case 2: v = st->ref; break;
    case 3: v += old < 255; break;
    case 4: v -= old > 0; break;
    case 5: v = ~old; break;
    }
    return (old & ~mask) | (v & mask);
}

static int depth_test(G3D *d, u32 i, u32 z)
{
    const GFX2_3dDepthStencil *ds = &d->ds;
    if (!(ds->flags & 5)) return 1;
    if (d->zfmt == GFX2_FMT_Z16) {
        unsigned short *p = (unsigned short *)d->sw.depth + i;
        if (!compare(ds->zfunc, z, *p)) return 0;
        if (ds->flags & 2) *p = z;
        return 1;
    }
    u32 *p = (u32 *)d->sw.depth + i;
    u32 old = *p >> 8, low = *p & 255;
    const GFX2_3dStencil *st = &ds->front;
    int pass = !(ds->flags & 4) || compare(st->func, st->ref & st->mask, low & st->mask);
    int ok = pass && (!(ds->flags & 1) || compare(ds->zfunc, z, old));
    if (ds->flags & 4) low = stencil_op(st, !pass ? st->fail : ok ? st->zpass : st->zfail, low);
    if (ok && (ds->flags & 3) == 3) old = z;
    *p = (old << 8) | low;
    return ok;
}

static int fixed_z(float v, int limit)
{
    return v <= -1 ? -limit : v >= 1 ? limit : (int)(v*limit);
}

static void finish_span(G3D *d, const struct g3d_span *r, float z, float dz)
{
    struct g3d_sw *s = &d->sw;
    int shift = d->zfmt == GFX2_FMT_Z16 ? 15 : 7;
    int limit = shift == 15 ? 65535 << 15 : 16777215 << 7;
    int value = fixed_z(clamp_z(z), limit), step = fixed_z(dz, limit);
    for (int i = 0; i < r->n; ++i) s->kill[i] = 0;
    for (int u = 0; u < 2; ++u)
        if (s->need & (1u << u)) g3d_sw_tex_span(d, u, r, s->tex[u]);
    if (s->need & 4) g3d_sw_combine_span(d, r);
    u32 offset = r->y*d->w + r->x0;
    for (int i = 0; i < r->n; ++i) {
        if (!s->kill[i] && !depth_test(d, offset+i, value >> shift)) s->kill[i] = 1;
        value = step > limit-value ? limit : max_i(0, value+step);
    }
    if (s->need & 8) g3d_sw_blend_span(d, r);
    unsigned char *row = s->color + r->y*s->pitch;
    for (int i = 0; i < r->n; ++i) {
        if (s->kill[i]) continue;
        if (d->fmt == GFX2_FMT_RGB565)
            ((unsigned short *)row)[r->x0+i] = g3d_le16(rgb565(s->col[i]));
        else
            ((u32 *)row)[r->x0+i] = g3d_le32(0xff000000 | s->col[i]);
    }
}

/* z だけは rhw を掛けない。点と線は w = 1 として同じ行処理に渡す。 */
enum { Z, W, ST, COLOR = ST+4, NATTR = COLOR+8 };
struct attrs { float f[NATTR]; };

/* 霧だけの時は鏡面の RGB を飛ばし、係数を色の直後に置く。 */
static int channels(u32 flags)
{
    return 4 + ((flags & GFX2_RS_SPECULAR) ? 3 : 0) + !!(flags & GFX2_RS_FOG);
}

static int shift_for(int k, int count)
{
    return k == 4 && count == 5 ? 24 : 8*(k%4);
}

static struct attrs attributes(const G3D_TLV *v, float w, int count)
{
    struct attrs a = {{clamp_z(v->z), w, v->s*w, v->t*w, v->s2*w, v->t2*w}};
    for (int i = 0; i < count; ++i)
        a.f[COLOR+i] = (((i < 4 ? v->color : v->spec) >> shift_for(i, count)) & 255) * w;
    return a;
}

static int fixed_color(float c, double inv)
{
    float v = c * inv;
    return v <= 0 ? 0 : v >= 255 ? 255 << 16 : (int)(v*65536 + 64);
}

static void shade(G3D *d, struct g3d_span *r, const float *a, const float *dx,
                  const G3D_TLV *flat)
{
    struct g3d_sw *s = &d->sw;
    r->w0 = a[W];
    r->dw = dx[W];
    for (int i = 0; i < 4; ++i) {
        r->st[i/2][i%2] = a[ST+i];
        r->dst[i/2][i%2] = dx[ST+i];
    }
    for (int i = 0; i < r->n; ++i) {
        s->col[i] = flat ? flat->color : 0;
        s->spc[i] = flat ? flat->spec : 0;
    }
    if (!flat) {
        int count = channels(d->rs.flags), start[8];
        double inv = 1.0/a[W];
        for (int k = 0; k < count; ++k) start[k] = fixed_color(a[COLOR+k], inv);
        for (int i = 0; i < r->n; i += 16) {
            int end = min_i(i+16, r->n-1), n = end-i;
            if (n) inv = 1.0/(float)(a[W]+end*dx[W]);
            for (int k = 0; k < count; ++k) {
                u32 *p = k < 4 ? s->col : s->spc;
                int c = COLOR+k, shift = shift_for(k, count);
                int last = fixed_color(a[c]+end*dx[c], inv);
                int delta = last-start[k];
                int step = n == 16 ? delta/16 : n ? delta/n : 0;
                for (int j = i; j < end; ++j) {
                    p[j] |= (u32)(start[k] >> 16) << shift;
                    start[k] += step;
                }
                start[k] = last;
                if (end == r->n-1) p[end] |= (u32)(last >> 16) << shift;
            }
            if (end == r->n-1) break;
        }
    }
    finish_span(d, r, a[Z], dx[Z]);
}

static float edge(const G3D_TLV *a, const G3D_TLV *b, float y)
{
    return a->x + (y-a->y)*(b->x-a->x)/(b->y-a->y);
}

static void triangle(G3D *d, G3D_TLV v[3])
{
    struct g3d_sw *s = &d->sw;
    const G3D_TLV *flat = d->rs.flags & GFX2_RS_FLAT ? &v[2] : 0;
    int count = flat ? 0 : channels(d->rs.flags);
    struct attrs attr[3], dx, dy, row;
    for (int i = 0; i < 3; ++i) {
        v[i].x = g3d_floor(v[i].x*16 + 0.5f)*0.0625f;
        v[i].y = g3d_floor(v[i].y*16 + 0.5f)*0.0625f;
    }
    float x1 = v[1].x-v[0].x, x2 = v[2].x-v[0].x;
    float y1 = v[1].y-v[0].y, y2 = v[2].y-v[0].y;
    float area = x1*y2 - x2*y1;
    int front = d->rs.flags & GFX2_RS_FRONT_CCW ? area < 0 : area > 0;
    if (!area || (d->rs.cull & (front ? 1 : 2))) return;

    struct g3d_span r = {0};
    for (int u = 0; u < 2; ++u)
        if (s->need & (1u << u)) r.lod[u] = g3d_sw_lod(d, u, v, v+1, v+2);
    for (int i = 0; i < 3; ++i) attr[i] = attributes(v+i, v[i].rhw, count);
    for (int k = 0; k < COLOR+count; ++k) {
        float b = attr[1].f[k]-attr[0].f[k], c = attr[2].f[k]-attr[0].f[k];
        dx.f[k] = (b*y2-c*y1)/area;
        dy.f[k] = (c*x1-b*x2)/area;
    }
    const G3D_TLV *sorted[] = {v,v+1,v+2};
    for (int i = 0; i < 2; ++i)
        for (int j = i+1; j < 3; ++j) {
            const G3D_TLV *a = sorted[i], *b = sorted[j];
            if (a->y > b->y || (a->y == b->y && a->x > b->x)) {
                sorted[i] = b;
                sorted[j] = a;
            }
        }
    const G3D_TLV *top = sorted[0], *mid = sorted[1], *bot = sorted[2];
    int bottom = min_i(s->ry1, g3d_ceil(bot->y-0.5f));
    for (r.y = max_i(s->ry0, g3d_ceil(top->y-0.5f)); r.y < bottom; ++r.y) {
        float y = r.y+0.5f;
        int a = g3d_ceil(edge(top, bot, y)-0.5f);
        int b = g3d_ceil((y < mid->y ? edge(top, mid, y) : edge(mid, bot, y))-0.5f);
        r.x0 = max_i(s->rx0, min_i(a,b));
        r.n = min_i(s->rx1, max_i(a,b))-r.x0;
        if (r.n <= 0) continue;
        for (int k = 0; k < COLOR+count; ++k)
            row.f[k] = attr[0].f[k] + (r.x0+0.5f-v->x)*dx.f[k] + (y-v->y)*dy.f[k];
        shade(d, &r, row.f, dx.f, flat);
    }
}

static void point(G3D *d, const G3D_TLV *v)
{
    struct g3d_sw *s = &d->sw;
    int x = g3d_floor(v->x), y = g3d_floor(v->y);
    if (x < s->rx0 || x >= s->rx1 || y < s->ry0 || y >= s->ry1) return;
    struct g3d_span r = {.x0=x, .y=y, .n=1};
    struct attrs a = attributes(v, 1, 0), zero = {0};
    shade(d, &r, a.f, zero.f, v);
}

static void line(G3D *d, const G3D_TLV *a, const G3D_TLV *b)
{
    struct g3d_sw *s = &d->sw;
    const G3D_TLV *flat = d->rs.flags & GFX2_RS_FLAT ? b : 0;
    float dx = b->x-a->x, dy = b->y-a->y;
    int vertical = (dy < 0 ? -dy : dy) > (dx < 0 ? -dx : dx);
    if (vertical ? dy < 0 : dx < 0) {
        const G3D_TLV *tmp = b;
        b = a;
        a = tmp;
    }
    float start = vertical ? a->y : a->x, end = vertical ? b->y : b->x;
    float minor = vertical ? a->x : a->y, delta = vertical ? b->x-a->x : b->y-a->y;
    if (start == end) return;
    int i = max_i(vertical ? s->ry0 : s->rx0, g3d_ceil(start-0.5f));
    int stop = min_i(vertical ? s->ry1 : s->rx1, g3d_ceil(end-0.5f));
    int count = flat ? 0 : channels(d->rs.flags);
    struct attrs first = attributes(a, 1, count), last = attributes(b, 1, count), step, row, zero = {0};
    for (int k = 0; k < COLOR+count; ++k) step.f[k] = (last.f[k]-first.f[k])/(end-start);
    while (i < stop) {
        float offset = i+0.5f-start;
        int j = g3d_floor(minor + offset*delta/(end-start));
        struct g3d_span r = {.x0=vertical ? j : i, .y=vertical ? i : j, .n=1};
        /* x が主なら、次の行境界までを 1 本にする。下向きだけ境界を次の行に含める。 */
        if (!vertical) {
            int next = stop;
            if (delta) {
                float cross = start + (j+(delta > 0)-minor)*(end-start)/delta - 0.5f;
                if (cross < stop) {
                    next = delta > 0 ? g3d_ceil(cross) : g3d_floor(cross)+1;
                    /* 境界を逆算した時の丸めを元の式で確かめる。 */
                    if (next > i+1 && g3d_floor(minor+(next-0.5f-start)*delta/(end-start)) != j)
                        --next;
                    if (next < stop && g3d_floor(minor+(next+0.5f-start)*delta/(end-start)) == j)
                        ++next;
                }
            }
            r.n = max_i(1, next-i);
        }
        if (r.x0 >= s->rx0 && r.x0 < s->rx1 && r.y >= s->ry0 && r.y < s->ry1) {
            for (int k = 0; k < COLOR+count; ++k) row.f[k] = first.f[k] + offset*step.f[k];
            shade(d, &r, row.f, vertical ? zero.f : step.f, flat);
        }
        i += r.n;
    }
}

static int prepare(G3D *d)
{
    d->sw.need = 0;
    for (int u = 0; u < 2; ++u) {
        if (!d->tx[u].sid) continue;
        int rc = g3d_sw_texture(d, u);
        if (rc) return rc;
    }
    if (d->tx[0].sid || d->tx[1].sid || d->bl.flags || (d->bl.mask_off & 7) ||
        (d->rs.flags & (GFX2_RS_SPECULAR | GFX2_RS_FOG | GFX2_RS_STIPPLE)))
        return g3d_sw_combine(d);
    return 0;
}

int g3d_sw_draw(G3D *d, u32 prim, const G3D_TLV *v, u32 n, const unsigned short *index, u32 ni)
{
    if (!bounds(d, 1)) return 0;
    u32 flags = d->rs.flags;
    if (prim < GFX2_PRIM_TRIANGLES) d->rs.flags &= ~GFX2_RS_STIPPLE;
    int rc = prepare(d);
    if (!rc) {
        u32 count = index ? ni : n;
        u32 size = g3d_size(prim);
        for (u32 i = 0; i <= count-size; i += prim == 2 || prim == 5 ? size : 1) {
            u32 at[3];
            g3d_primitive(prim, index, i, at);
            if (size == 1) point(d, v+at[0]);
            else if (size == 2) line(d, v+at[0], v+at[1]);
            else {
                G3D_TLV tri[] = {v[at[0]],v[at[1]],v[at[2]]};
                triangle(d, tri);
            }
        }
    }
    d->rs.flags = flags;
    return rc;
}
