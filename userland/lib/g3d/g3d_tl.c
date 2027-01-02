#include "g3d_int.h"
#include <stddef.h>

int g3d_e_matrix(G3D *d, u32 which, const G3D_Mat *m)
{
    if (!d || which > 1 || !m) return OS32_ERR_INVAL;
    d->tl_dirty |= 1;
    if (which) d->proj = *m;
    else d->mv = *m;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            float sum = 0;
            for (int k = 0; k < 4; ++k) sum += d->proj.m[r][k] * d->mv.m[k][c];
            d->mvp.m[r][c] = sum;
        }
    return 0;
}

int g3d_e_lights(G3D *d, const G3D_Light *l, u32 n, const G3D_Material *m)
{
    if (!d || n > G3D_MAX_LIGHTS || (n && !l)) return OS32_ERR_INVAL;
    d->tl_dirty |= 2;
    d->nlight = n;
    for (u32 i = 0; i < n; ++i) d->light[i] = l[i];
    d->mat = m ? *m : (G3D_Material){.ambient={1,1,1,1}, .diffuse={1,1,1,1}};
    return 0;
}

static float dot(const float *a, const float *b)
{
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

static float g3d_rsqrt(float x)
{
    union { float f; u32 i; } y = {.f=x};
    y.i = 0x5f3759df - (y.i >> 1);
    for (int i = 0; i < 2; ++i) y.f *= 1.5f - 0.5f*x*y.f*y.f;
    return y.f;
}

static float normalize(float *v, float fallback_z)
{
    float x = dot(v, v);
    if (x < 1e-20f) {
        v[0] = v[1] = 0;
        v[2] = fallback_z;
        return 0;
    }
    float inv = g3d_rsqrt(x);
    for (int i = 0; i < 3; ++i) v[i] *= inv;
    return x * inv;
}

static u32 channel(float v)
{
    return v <= 0 ? 0 : v >= 1 ? 255 : (int)(v*255 + 0.5f);
}

struct lighting {
    float dir[G3D_MAX_LIGHTS][3], half[G3D_MAX_LIGHTS][3];
    float ambient[3];
    int power, has_point;
};

static void prepare_lights(const G3D *d, struct lighting *lit)
{
    const G3D_Material *m = &d->mat;
    lit->power = m->power <= 0 ? 0 : m->power >= 128 ? 128 : (int)(m->power + 0.5f);
    lit->has_point = 0;
    float ambient[3] = {0};
    for (u32 j = 0; j < d->nlight; ++j) {
        const G3D_Light *l = &d->light[j];
        for (int i = 0; i < 3; ++i) ambient[i] += l->ambient[i];
        if (l->kind) {
            lit->has_point = 1;
            continue;
        }
        float *dir = lit->dir[j], *half = lit->half[j];
        for (int i = 0; i < 3; ++i) dir[i] = l->pos[i];
        normalize(dir, 0);
        for (int i = 0; i < 3; ++i) half[i] = dir[i];
        half[2] += 1;
        normalize(half, 1);
    }
    for (int i = 0; i < 3; ++i) lit->ambient[i] = m->ambient[i]*ambient[i];
}

static void illuminate(const G3D *d, const struct lighting *lit, const G3D_Vertex *v,
                       const float *pos, G3D_TLV *out)
{
    out->spec = 0xff000000;
    out->color = v->color;
    if (!d->nlight) return;
    float normal[] = {v->nx, v->ny, v->nz}, eye[3], n[3];
    float diffuse[3] = {0}, spec[3] = {0};
    const G3D_Material *m = &d->mat;
    for (int i = 0; i < 3; ++i) {
        if (lit->has_point) eye[i] = dot(d->mv.m[i], pos) + d->mv.m[i][3];
        n[i] = dot(d->mv.m[i], normal);
    }
    normalize(n, 0);
    for (u32 j = 0; j < d->nlight; ++j) {
        const G3D_Light *l = &d->light[j];
        float local[3], att = 1;
        const float *dir = lit->dir[j];
        if (l->kind) {
            for (int i = 0; i < 3; ++i) local[i] = l->pos[i] - eye[i];
            float len = normalize(local, 0);
            if (l->range > 0) att = len >= l->range ? 0 : 1 - len/l->range;
            dir = local;
        }
        float nd = dot(n, dir);
        if (nd <= 0) continue;
        if (l->kind) {
            local[2] += 1;
            normalize(local, 1);
        } else dir = lit->half[j];
        float nh = dot(n, dir), shine = 1;
        if (nh < 0) nh = 0;
        for (int e = lit->power; e; e >>= 1) {
            if (e & 1) shine *= nh;
            nh *= nh;
        }
        for (int i = 0; i < 3; ++i) {
            diffuse[i] += att * nd * l->color[i];
            spec[i] += att * shine * l->color[i];
        }
    }
    out->color = channel((v->color >> 24)/255.f * m->diffuse[3]) << 24;
    for (int i = 0; i < 3; ++i) {
        int shift = 16 - 8*i;
        float base = ((v->color >> shift) & 255)/255.f;
        out->color |= channel(base * (lit->ambient[i] + m->diffuse[i]*diffuse[i])) << shift;
        out->spec |= channel(m->specular[i]*spec[i]) << shift;
    }
}

/* 切り終わるまで色を量子化しない。 */
struct vertex {
    float p[4], st[4], rgba[8];
};

static struct vertex unpack(const G3D_TLV *v)
{
    struct vertex a = {{v->x,v->y,v->z,v->rhw}, {v->s,v->t,v->s2,v->t2}};
    for (int i = 0; i < 8; ++i)
        a.rgba[i] = ((i < 4 ? v->color : v->spec) >> (8*(i%4))) & 255;
    return a;
}

static float distance(const struct vertex *v, int plane)
{
    float x = v->p[plane/2];
    if (plane == 4) return x;
    return v->p[3] + (plane & 1 ? -x : x);
}

static struct vertex intersection(const struct vertex *a, const struct vertex *b, float da, float db)
{
    float t = da/(da-db);
    struct vertex v;
    for (int i = 0; i < 4; ++i) {
        v.p[i] = a->p[i] + t*(b->p[i]-a->p[i]);
        v.st[i] = a->st[i] + t*(b->st[i]-a->st[i]);
    }
    for (int i = 0; i < 8; ++i) v.rgba[i] = a->rgba[i] + t*(b->rgba[i]-a->rgba[i]);
    return v;
}

static int clip(struct vertex *v, int n)
{
    struct vertex tmp[9];
    for (int p = 0; p < 6; ++p) {
        if (n <= 2) {
            float a = distance(v, p), b = distance(v+n-1, p);
            if (a < 0 && b < 0) return 0;
            if (a < 0) v[0] = intersection(v+1, v, b, a);
            if (b < 0) v[1] = intersection(v, v+1, a, b);
            continue;
        }
        int inside = 0;
        for (int i = 0; i < n; ++i) inside += distance(v+i, p) >= 0;
        if (!inside) return 0;
        if (inside == n) continue;
        int k = 0;
        for (int i = 0, j = n-1; i < n; j = i++) {
            float a = distance(v+j, p), b = distance(v+i, p);
            if (a > 0 && b < 0) tmp[k++] = intersection(v+j, v+i, a, b);
            if (a < 0 && b > 0) tmp[k++] = intersection(v+i, v+j, b, a);
            if (b >= 0) tmp[k++] = v[i];
        }
        if (k < 3) return 0;
        n = k;
        for (int i = 0; i < n; ++i) v[i] = tmp[i];
    }
    return n;
}

void g3d_viewport(const G3D *d, float v[4])
{
    float x = d->rs.vx, y = d->rs.vy, w = d->rs.vw, h = d->rs.vh;
    if (!d->rs.vw) {
        GFX2_3dRef ref = d->tg.ncolor ? d->tg.color[0] : d->tg.depth;
        x = y = 0;
        w = d->w;
        h = d->h;
        if (ref.sid && ref.sid <= G3D_MAX_OBJECTS) {
            const GFX2_SurfaceSpec *s = &d->obj[ref.sid-1].spec;
            w = (s->w >> ref.level) ?: 1;
            h = (s->h >> ref.level) ?: 1;
        }
    }
    v[0] = x;
    v[1] = y;
    v[2] = w;
    v[3] = h;
}

static void project(G3D *d, G3D_TLV *v)
{
    float view[4];
    g3d_viewport(d, view);
    float x = view[0], y = view[1], w = view[2], h = view[3];
    double inv = 1.0/v->rhw;
    v->x = x + (v->x*inv+1)*w/2;
    v->y = y + (1-v->y*inv)*h/2;
    v->z *= inv;
    v->rhw = inv;
}

static G3D_TLV pack(G3D *d, const struct vertex *v)
{
    G3D_TLV out = {v->p[0], v->p[1], v->p[2], v->p[3], 0, 0,
                   v->st[0], v->st[1], v->st[2], v->st[3]};
    project(d, &out);
    for (int i = 0; i < 4; ++i) {
        out.color |= (u32)(v->rgba[i]+0.5f) << (8*i);
        out.spec |= (u32)(v->rgba[i+4]+0.5f) << (8*i);
    }
    return out;
}

int g3d_e_draw(G3D *d, u32 prim, const G3D_Vertex *v, u32 n, const unsigned short *index, u32 ni)
{
    if (!d || !v || !n || (index && !ni) || !prim || prim > 10) return OS32_ERR_INVAL;
    if (index)
        for (u32 i = 0; i < ni; ++i)
            if (index[i] >= n) return OS32_ERR_INVAL;
    if (prim == 3 || prim > 7) return OS32_ERR_NOSYS;
    u32 size = g3d_size(prim);
    u32 count = index ? ni : n, mode = size == 3 ? 5 : size;
    if (count < size) return 0;
    if (d->route == G3D_ROUTE_FIXED && d->vb_n &&
        ((d->caps.vs_version == 1 && !(d->rs.flags & GFX2_RS_DEPTH_CLAMP)) ||
         (d->caps.vs_version == 2 && !(d->rs.flags & GFX2_RS_FLAT) && !d->tx[1].sid)))
        return g3d_e_draw_model(d, prim, v, n, index, count);
    if (d->tl_cap < n+192) {
        if (d->tl) kapi->mem_free(d->tl);
        d->tl_cap = 0;
        d->tl = kapi->mem_alloc((n+192)*sizeof(G3D_TLV));
        if (!d->tl) return OS32_ERR_NOSPC;
        d->tl_cap = n+192;
    }
    G3D_TLV *buf = d->tl, *batch = buf+n;
    struct lighting lit;
    if (d->nlight) prepare_lights(d, &lit);
    /* 独立した点・線・三角形は全点が内側なら、色の展開と再量子化も省ける。
     * 帯・扇とフラット色は従来通りプリミティブ単位に展開する。 */
    int inside = prim == mode && !(d->rs.flags & GFX2_RS_FLAT);
    for (u32 i = 0; i < n; ++i) {
        float pos[] = {v[i].x,v[i].y,v[i].z}, p[4];
        for (int j = 0; j < 4; ++j) p[j] = dot(d->mvp.m[j], pos) + d->mvp.m[j][3];
        buf[i] = (G3D_TLV){p[0],p[1],p[2],p[3],0,0,v[i].s,v[i].t,v[i].s2,v[i].t2};
        illuminate(d, &lit, v+i, pos, buf+i);
        if (inside && !(p[0] >= -p[3] && p[0] <= p[3] && p[1] >= -p[3] &&
                        p[1] <= p[3] && p[2] >= 0 && p[2] <= p[3]))
            inside = 0;
    }
    if (inside) {
        for (u32 i = 0; i < n; ++i) project(d, buf+i);
        return index ? g3d_e_draw_tlv(d, prim, buf, n, index, count)
                     : g3d_e_draw_tlv(d, prim, buf, n, NULL, 0);
    }
    u32 used = 0;
    for (u32 i = 0; i <= count-size; i += prim == mode ? size : 1) {
        u32 at[3];
        struct vertex poly[9];
        g3d_primitive(prim, index, i, at);
        for (u32 j = 0; j < size; ++j) {
            G3D_TLV a = buf[at[j]];
            if (d->rs.flags & GFX2_RS_FLAT) {
                a.color = buf[at[size-1]].color;
                a.spec = buf[at[size-1]].spec;
            }
            poly[j] = unpack(&a);
        }
        u32 total = clip(poly, size);
        for (u32 end = size; end <= total; ++end) {
            for (u32 j = 0; j < size; ++j)
                batch[used++] = pack(d, &poly[j ? end-size+j : 0]);
            if (used == 192) {
                int rc = g3d_e_draw_tlv(d, mode, batch, used, NULL, 0);
                if (rc) return rc;
                used = 0;
            }
        }
    }
    return used ? g3d_e_draw_tlv(d, mode, batch, used, NULL, 0) : 0;
}
