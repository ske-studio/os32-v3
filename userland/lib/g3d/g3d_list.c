#include "g3d_int.h"
#include <stddef.h>
#include <string.h>

#define TRY(call) do { int result = (call); if (result) return result; } while (0)
#define HEADER(code, type) {code, sizeof(type)}
#define RGB565_COLORS 65536u
#define VB_BYTES 262144u
#define PROGRAM_BYTES offsetof(GFX2_3dProgram, code)
#define CONST_BYTES(n) (offsetof(GFX2_3dConstant, v) + 16 * (n))

static u32 min_u(u32 a, u32 b) { return a < b ? a : b; }
static u32 dim(u32 n, u32 l) { return n >> l ? n >> l : 1; }
static int first(int rc, int next) { return rc ? rc : next; }
static void release(void *p) { if (p) kapi->mem_free(p); }

static struct g3d_obj *object(G3D *d, u32 id, u32 kind)
{
    if (!d || !id || id > G3D_MAX_OBJECTS || d->obj[id-1].kind != kind) return NULL;
    return &d->obj[id-1];
}

static int destroy(struct g3d_obj *o)
{
    int rc = 0;
    if (o->va) rc = kapi->gfx2_unlock(o->sid);
    if (o->sid) rc = first(rc, kapi->gfx2_surface_free(o->sid));
    for (int i = 10; i >= 0; --i) release(o->level[i]);
    release(o->consts);
    release(o->code);
    memset(o, 0, sizeof(*o));
    return rc;
}

static u32 output(G3D *d)
{
    return d->mid_sid ? d->mid_sid : d->present_sid;
}

static int unlock(G3D *d)
{
    int rc = 0;
    if (d->sw.color) {
        d->sw.color = NULL;
        return kapi->gfx2_unlock(output(d));
    }
    for (int i = 0; i < 4; ++i)
        if (d->vb_locked & (1u << i)) rc = first(rc, kapi->gfx2_unlock(d->vb_sid[i]));
    d->vb_locked = 0;
    for (int i = 0; i < G3D_MAX_OBJECTS; ++i) {
        struct g3d_obj *o = &d->obj[i];
        if (o->va) rc = first(rc, kapi->gfx2_unlock(o->sid));
        o->va = NULL;
    }
    return rc;
}

static int drop_present(G3D *d)
{
    int rc = 0;
    if (d->present) rc = d->host->free(d->present);
    d->present = NULL;
    d->present_sid = 0;
    if (d->line) rc = first(rc, d->host->free(d->line));
    if (d->mid) rc = first(rc, d->host->free(d->mid));
    else if (d->mid_sid) rc = first(rc, kapi->gfx2_surface_free(d->mid_sid));
    d->line = d->mid = NULL;
    d->line_sid = d->mid_sid = 0;
    d->index_hw = 0;
    return rc;
}

static int drop_targets(G3D *d)
{
    int rc = 0;
    if (d->depth_sid) rc = kapi->gfx2_surface_free(d->depth_sid);
    if (d->color_sid) rc = first(rc, kapi->gfx2_surface_free(d->color_sid));
    return rc;
}

static int dispose(G3D *d)
{
    int rc = unlock(d);
    for (int i = 0; i < G3D_MAX_OBJECTS; ++i)
        if (d->obj[i].kind) rc = first(rc, destroy(&d->obj[i]));
    rc = first(rc, drop_targets(d));
    for (int i = 3; i >= 0; --i)
        if (d->vb_sid[i]) rc = first(rc, kapi->gfx2_surface_free(d->vb_sid[i]));
    release(d->list);
    release(d->sw.col);
    release(d->sw.depth);
    release(d->lut);
    release(d->tl);
    rc = first(rc, drop_present(d));
    release(d);
    return rc;
}

int g3d_e_close(G3D *d)
{
    return d ? dispose(d) : OS32_ERR_INVAL;
}

static int surface(G3D *d, GFX2_SurfaceSpec spec, u32 *sid, GFX2_SurfaceLayout *layout)
{
    GFX2_SurfaceLayout tmp;
    u32 s;
    TRY(kapi->gfx2_surface_create_ex(d->a, &spec, &s, layout ? layout : &tmp));
    *sid = s;
    return 0;
}

static int buffer(G3D *d, u32 pool, u32 bytes, u32 *sid)
{
    GFX2_SurfaceSpec spec = {.shape=GFX2_SHAPE_BUFFER, .pool=pool, .bytes=bytes,
                             .usage=GFX2_USE_BUFFER, .levels=1, .samples=1};
    return surface(d, spec, sid, NULL);
}

static int plane(G3D *d, GXSurface **out, u32 *sid, u32 fmt, u32 usage)
{
    u32 a, ag, sg;
    GXSurface *s;
    TRY(d->host->create(d->gx, d->w, d->h, fmt, usage, &s));
    *out = s;
    TRY(d->host->ident(d->gx, s, &a, &ag, sid, &sg));
    if (usage == GX_USAGE_REUSE) {
        GFX2_SurfaceDesc desc;
        TRY(kapi->gfx2_surface_desc(*sid, &desc));
        if (desc.pool != GFX2_POOL_VRAM) return OS32_ERR_NOSPC;
    }
    return 0;
}

static GFX2_Op download(G3D *d, u32 dst)
{
    return (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY,
                     .src=d->line_sid ? d->line_sid : d->color_sid, .dst=dst,
                     .sw=d->w, .sh=d->h, .dw=d->w, .dh=d->h};
}

static int can_download(G3D *d, u32 dst)
{
    GFX2_Op op = download(d, dst);
    u32 how;
    TRY(kapi->gfx2_check_actual(d->a, d->ag, &op, &how));
    return how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

static int unavailable(int rc)
{
    return rc == OS32_ERR_INVAL || rc == OS32_ERR_NOSYS || rc == OS32_ERR_NOSPC;
}

static int middle_plane(G3D *d, u32 usage)
{
    /* 3D の COPY の行き先は VRAM だけ。2D で直接 GART へ写せる時は M をそこに置く。
     * T が行の並びでなく写せない時 (2 の累乗の大きさ) は、行の並びの面 L を間に挟む。 */
    if (d->route && d->caps.gart_bytes) {
        u32 sid;
        int rc = kapi->gfx2_surface_create(d->a, d->w, d->h, d->fmt, GFX2_POOL_GART,
                                           GFX2_USE_RENDER2D, &sid);
        if (!rc) {
            d->mid_sid = sid;
            rc = can_download(d, sid);
            if (rc == OS32_ERR_NOSYS) {
                TRY(plane(d, &d->line, &d->line_sid, d->fmt, usage));
                rc = can_download(d, sid);
            }
            if (!rc) return 0;
            d->mid_sid = 0;
            TRY(kapi->gfx2_surface_free(sid));
        }
        if (!unavailable(rc)) return rc;
    }
    if (d->line) { /* GART へ写せない。L をそのまま M にする。 */
        d->mid = d->line;
        d->mid_sid = d->line_sid;
        d->line = NULL;
        d->line_sid = 0;
        return 0;
    }
    return plane(d, &d->mid, &d->mid_sid, d->fmt, usage);
}

static int planes(G3D *d)
{
    u32 usage = d->route ? GX_USAGE_REUSE : GX_USAGE_CPU;
    if (d->route) {
        GFX2_SurfaceSpec s = {.w=d->w, .h=d->h, .d=1, .fmt=d->fmt, .pool=GFX2_POOL_VRAM,
                              .usage=GFX2_USE_TARGET, .levels=1, .samples=1};
        TRY(surface(d, s, &d->color_sid, NULL));
        s.fmt = d->zfmt;
        TRY(surface(d, s, &d->depth_sid, NULL));
    }
    int indexed = d->screen_fmt == GFX2_FMT_INDEX8;
    if (d->route && indexed) {
        int rc = plane(d, &d->present, &d->present_sid, d->screen_fmt, usage);
        if (!rc) rc = can_download(d, d->present_sid);
        if (!rc) {
            d->index_hw = 1;
            return 0;
        }
        if (!unavailable(rc)) return rc;
        TRY(drop_present(d));
    }
    if (indexed) {
        TRY(middle_plane(d, usage));
        usage = GX_USAGE_CPU;
    }
    return plane(d, &d->present, &d->present_sid, d->screen_fmt, usage);
}

static const GFX2_3dTarget target = {
    .h=HEADER(GFX2_EXT_3D_TARGET, GFX2_3dTarget), .ncolor=1,
    .color={{G3D_TARGET_COLOR}}, .depth={G3D_TARGET_DEPTH}
};

static u32 attr_count(const G3D *d, u32 stride)
{
    return stride == 40 || (stride == 44 && d->caps.vs_version == 1) ? 5 : 4;
}

static void vertex_attrs(const G3D *d, GFX2_3dAttr *a, u32 sid, u32 off, u32 stride)
{
    static const GFX2_3dAttr attrs[] = {
        {0,0,0,0,GFX2_ATTR_F32,4}, {3,0,16,0,GFX2_ATTR_BGRA8,4},
        {4,0,20,0,GFX2_ATTR_BGRA8,4}, {8,0,24,0,GFX2_ATTR_F32,2}, {9,0,32,0,GFX2_ATTR_F32,2}
    };
    static const GFX2_3dAttr model[] = {
        {0,0,0,0,GFX2_ATTR_F32,3}, {2,0,12,0,GFX2_ATTR_F32,3},
        {3,0,24,0,GFX2_ATTR_BGRA8,4}, {8,0,28,0,GFX2_ATTR_F32,2}, {9,0,36,0,GFX2_ATTR_F32,2}
    };
    for (u32 i = 0; i < attr_count(d, stride); ++i) {
        a[i] = stride == 44 ? model[i] : attrs[i];
        a[i].sid = sid;
        a[i].offset += off;
        a[i].stride = stride;
    }
}

static int try_vram_vertices(G3D *d)
{
    u32 sid;
    int rc = buffer(d, GFX2_POOL_VRAM, VB_BYTES, &sid);
    if (rc) return unavailable(rc) ? 0 : rc;

    struct vertex4 {
        GFX2_ExtHeader h;
        u32 n, inline_words;
        GFX2_3dAttr a[4];
    };
    struct {
        GFX2_ExtList list;
        GFX2_3dTarget t;
        struct vertex4 v;
        GFX2_3dDraw draw;
    } probe = {
        .list={.h={GFX2_EXT_LIST, sizeof(probe)}, .check=1},
        .t=target,
        .v={.h=HEADER(GFX2_EXT_3D_VERTEX, struct vertex4), .n=4},
        .draw={.h=HEADER(GFX2_EXT_3D_DRAW, GFX2_3dDraw), .prim=GFX2_PRIM_TRIANGLES, .count=3}
    };
    probe.t.color[0].sid = d->color_sid;
    probe.t.depth.sid = d->depth_sid;
    vertex_attrs(d, probe.v.a, sid, 0, 32);
    rc = kapi->gfx2_extended(d->a, d->ag, &probe.list.h);
    if (rc != GFX2_HOW_HW) return kapi->gfx2_surface_free(sid);
    d->vb_sid[0] = sid;
    d->vb_n = 1;
    return 0;
}

static int prepare(G3D *d, u32 want)
{
    GFX2_SessionInfo session;
    GFX2_ExtCaps c;
    GFX2_Caps *p = &d->caps;
    u32 sid, sg, w = d->w;
    TRY(d->host->ident(d->gx, NULL, &d->a, &d->ag, &sid, &sg));
    TRY(kapi->gfx2_caps(d->a, p, sizeof(*p)));
    TRY(kapi->gfx2_session_info(d->a, &session));
    d->colors = session.colors;
    d->screen_fmt = session.transfer_fmt;
    if (d->screen_fmt != GFX2_FMT_INDEX8 && d->screen_fmt != GFX2_FMT_RGB565 &&
        d->screen_fmt != GFX2_FMT_XRGB8888) return OS32_ERR_NOSYS;
    TRY(kapi->gfx2_ext_caps(d->a, d->ag, GFX2_EXT_LIST, &c));
    if (want == G3D_ROUTE_AUTO) want = c.now_hw ? G3D_ROUTE_FIXED : G3D_ROUTE_CPU;
    if (!(want ? c.now_hw : c.now_sw) ||
        (want == G3D_ROUTE_PROGRAM && (p->vs_version != 1 || p->ps_version != 1)))
        return OS32_ERR_NOSYS;
    d->route = want;
    d->fmt = d->screen_fmt == GFX2_FMT_INDEX8 ? GFX2_FMT_RGB565 : d->screen_fmt;
    d->zfmt = d->fmt == GFX2_FMT_RGB565 ? GFX2_FMT_Z16 : GFX2_FMT_Z24S8;
    if (!want) {
        p->tier3d_now = p->max_tex_d = p->max_streams = p->max_rt = p->max_samples = 1;
        p->vs_version = p->ps_version = p->max_aniso = p->max_vp_const = 0;
        p->max_inline_words = p->y_bias_256 = 0;
        p->max_tex_w = p->max_tex_h = 1024;
        p->max_tex_stages = 2;
        p->max_prim = p->max_index = 65535;
        struct g3d_sw *s = &d->sw;
        s->depth = kapi->mem_alloc(w * d->h * (d->zfmt == GFX2_FMT_Z16 ? 2 : 4));
        if (!s->depth) return OS32_ERR_NOSPC;
        s->col = kapi->mem_alloc(w * 17);
        if (!s->col) return OS32_ERR_NOSPC;
        s->spc = s->col + w;
        s->tex[0] = s->spc + w;
        s->tex[1] = s->tex[0] + w;
        s->kill = (unsigned char *)(s->tex[1] + w);
    } else {
        d->list = kapi->mem_alloc(GFX2_LIST_MAX);
        if (!d->list) return OS32_ERR_NOSPC;
        if (p->gart_bytes) {
            d->vb_n = 4;
            for (int i = 0; i < 4; ++i)
                TRY(buffer(d, GFX2_POOL_GART, VB_BYTES, &d->vb_sid[i]));
        }
    }
    TRY(planes(d));
    if (d->route && !p->gart_bytes) TRY(try_vram_vertices(d));
    if (d->mid_sid) {
        d->lut = kapi->mem_alloc(2 * RGB565_COLORS);
        if (!d->lut) return OS32_ERR_NOSPC;
        d->lut_ok = d->lut + RGB565_COLORS;
        memset(d->lut_ok, 0, RGB565_COLORS);
    }
    d->tg = target;
    d->rs.h = (GFX2_ExtHeader)HEADER(GFX2_EXT_3D_RASTER, GFX2_3dRaster);
    d->ds.h = (GFX2_ExtHeader)HEADER(GFX2_EXT_3D_DEPTH_STENCIL, GFX2_3dDepthStencil);
    d->bl.h = (GFX2_ExtHeader)HEADER(GFX2_EXT_3D_BLEND, GFX2_3dBlend);
    for (int i = 0; i < 4; ++i) d->mv.m[i][i] = d->proj.m[i][i] = d->mvp.m[i][i] = 1;
    return 0;
}

int g3d_e_open(const G3D_Host *host, GX *g, int w, int h, u32 want, G3D **out)
{
    if (!g || !out || w < 1 || h < 1 || w > 4096 || h > 4096 || want > G3D_ROUTE_AUTO)
        return OS32_ERR_INVAL;
    G3D *d = kapi->mem_alloc(sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    memset(d, 0, sizeof(*d));
    d->host = host;
    d->gx = g;
    d->w = w;
    d->h = h;
    int rc = prepare(d, want);
    int cpu = rc == OS32_ERR_NOSPC && want == G3D_ROUTE_AUTO && d->route;
    if (rc) dispose(d);
    if (cpu) return g3d_e_open(host, g, w, h, G3D_ROUTE_CPU, out);   /* カードに面が入らない */
    if (!rc) *out = d;
    return rc;
}

int g3d_e_info(G3D *d, u32 *route, GFX2_Caps *caps)
{
    if (!d) return OS32_ERR_INVAL;
    if (route) *route = d->route;
    if (caps) *caps = d->caps;
    return 0;
}

int g3d_e_flush(G3D *d)
{
    if (!d) return OS32_ERR_INVAL;
    int rc = unlock(d);
    if (!d->open) return rc;
    GFX2_ExtList *list = (void *)d->list;
    list->h.bytes = d->used;
    if (!rc) rc = kapi->gfx2_extended(d->a, d->ag, &list->h);
    d->open = d->vb_used = d->vpos = 0;
    if (d->vb_n) d->vb = (d->vb + 1) % d->vb_n;
    return rc;
}

static void *append(G3D *d, const void *p, u32 bytes)
{
    void *dst = d->list + d->used;
    d->used += bytes;
    if (p) memcpy(dst, p, bytes);
    return dst;
}

static u32 resolve(G3D *d, u32 id)
{
    if (id == G3D_TARGET_COLOR) return d->color_sid;
    if (id == G3D_TARGET_DEPTH) return d->depth_sid;
    return id ? d->obj[id-1].sid : 0;
}

static void emit_program(G3D *d, u32 stage, u32 id)
{
    GFX2_3dProgram p = {.h={GFX2_EXT_3D_PROGRAM, PROGRAM_BYTES}, .stage=stage};
    struct g3d_obj *o = object(d, id, 2);
    if (o) {
        memcpy(&p, &o->head, PROGRAM_BYTES);
        p.h = (GFX2_ExtHeader){GFX2_EXT_3D_PROGRAM, PROGRAM_BYTES + (stage ? o->head.words * 4 : 0)};
        p.sid = o->sid;
        p.offset = o->slot * o->slot_bytes;
        if (!stage) o->used = 1;
    }
    append(d, &p, PROGRAM_BYTES);
    if (o && stage) append(d, o->code, p.words * 4);
}

static void emit(G3D *d, const GFX2_ExtHeader *h)
{
    void *dst = append(d, h, h->bytes);
    if (h->code == GFX2_EXT_3D_RASTER && d->route == G3D_ROUTE_FIXED && d->caps.vs_version == 1) {
        g3d_vs_raster(d, dst);
    } else if (h->code == GFX2_EXT_3D_RASTER && d->caps.vs_version == 2) {
        ((GFX2_3dRaster *)dst)->flags &= ~GFX2_RS_FLAT;
    } else if (h->code == GFX2_EXT_3D_TARGET) {
        GFX2_3dTarget *t = dst;
        for (int i = 0; i < 4; ++i) t->color[i].sid = resolve(d, t->color[i].sid);
        t->depth.sid = resolve(d, t->depth.sid);
    } else if (h->code == GFX2_EXT_3D_TEXTURE) {
        GFX2_3dTexture *t = dst;
        t->sid = resolve(d, t->sid);
    }
}

static void begin(G3D *d, int replay)
{
    if (d->open) return;
    d->open = 1;
    d->tl_on = 0;
    d->tl_dirty = 3;
    d->used = 0;
    GFX2_ExtList list = {.h={GFX2_EXT_LIST, 0}};
    append(d, &list, sizeof(list));
    if (!replay) return;
    emit(d, &d->tg.h);
    emit(d, &d->rs.h);
    emit(d, &d->ds.h);
    emit(d, &d->bl.h);
    for (int i = 1; i >= 0; --i)
        if (d->prog[i]) emit_program(d, i, d->prog[i]);
    for (int i = 0; i < 16; ++i)
        if (d->tx[i].sid) emit(d, &d->tx[i].h);
    if (d->vpc_n) {
        GFX2_3dConstant c = {.h={GFX2_EXT_3D_CONSTANT, CONST_BYTES(d->vpc_n)}, .count=d->vpc_n};
        append(d, &c, offsetof(GFX2_3dConstant, v));
        append(d, d->vpc, 16 * d->vpc_n);
    }
}

static int room(G3D *d, u32 bytes, int replay)
{
    if (d->open && bytes > GFX2_LIST_MAX - d->used) TRY(g3d_e_flush(d));
    begin(d, replay);
    return 0;
}

static int same(const void *a, const void *b, u32 bytes)
{
    const unsigned char *x = a, *y = b;
    for (u32 i = 0; i < bytes; ++i)
        if (x[i] != y[i]) return 0;
    return 1;
}

int g3d_e_state(G3D *d, const GFX2_ExtHeader *h)
{
    if (!d || !h) return OS32_ERR_INVAL;
    int cpu = !d->route;
    const void *record = h;
    switch (h->code) {
    case GFX2_EXT_3D_RASTER: {
        const GFX2_3dRaster *r = record;
        if (h->bytes != sizeof(*r)) return OS32_ERR_INVAL;
        if (cpu && ((r->flags & 0xffc0) || r->fill_front || r->fill_back || r->clip_planes ||
            r->sample_off || r->sprite || (r->point_size && r->point_size != 0x3f800000) ||
            (r->line_width && r->line_width != 8))) return OS32_ERR_NOSYS;
        d->rs = *r;
        break;
    }
    case GFX2_EXT_3D_TEXTURE: {
        const GFX2_3dTexture *t = record;
        if (h->bytes != sizeof(*t) || t->unit >= 16 || t->unit >= d->caps.max_tex_stages ||
            (t->sid && !object(d, t->sid, 1))) return OS32_ERR_INVAL;
        if (cpu && (t->wrap_s >= 4 || t->wrap_t >= 4 || t->aniso > 1 ||
            (t->flags & (GFX2_TX_UNNORMALIZED | GFX2_TX_SRGB | GFX2_TX_COMPARE)) ||
            ((t->flags & GFX2_TX_KEY) && (t->unit || t->min || t->mag || t->mip))))
            return OS32_ERR_NOSYS;
        d->tx[t->unit] = *t;
        break;
    }
    case GFX2_EXT_3D_PROGRAM: {
        const GFX2_3dProgram *p = record;
        if (h->bytes != PROGRAM_BYTES || p->stage > 1 || p->lang > 1) return OS32_ERR_INVAL;
        u32 id = p->lang ? p->sid : 0, bytes = PROGRAM_BYTES;
        if (p->lang) {
            if (d->route != G3D_ROUTE_PROGRAM) return OS32_ERR_NOSYS;
            struct g3d_obj *o = object(d, id, 2);
            if (!o || o->head.stage != p->stage) return OS32_ERR_INVAL;
            if (p->stage) bytes += 4 * o->head.words;
        }
        d->prog[p->stage] = id;
        if (p->stage) d->tl_on = 0;
        if (d->open) {
            if (bytes > GFX2_LIST_MAX - d->used) return g3d_e_flush(d);
            emit_program(d, p->stage, id);
        }
        return 0;
    }
    case GFX2_EXT_3D_CONSTANT: {
        const GFX2_3dConstant *c = record;
        if (h->bytes < CONST_BYTES(0) || c->count > 468 || h->bytes != CONST_BYTES(c->count))
            return OS32_ERR_INVAL;
        if (d->route != G3D_ROUTE_PROGRAM) return OS32_ERR_NOSYS;
        if (!c->count || c->first > min_u(468, d->caps.max_vp_const) ||
            c->count > min_u(468, d->caps.max_vp_const) - c->first) return OS32_ERR_INVAL;
        memcpy(d->vpc[c->first], c->v, c->count * 16);
        if (d->vpc_n < c->first + c->count) d->vpc_n = c->first + c->count;
        break;
    }
    case GFX2_EXT_3D_TARGET: {
        const GFX2_3dTarget *t = record;
        if (h->bytes != sizeof(*t) || t->op) return OS32_ERR_INVAL;
        for (int i = 0; i <= 4; ++i) {
            u32 id = i == 4 ? t->depth.sid : t->color[i].sid;
            if (id && id != G3D_TARGET_COLOR && id != G3D_TARGET_DEPTH && !object(d, id, 1))
                return OS32_ERR_INVAL;
        }
        if (cpu && !same(t, &target, sizeof(target))) return OS32_ERR_NOSYS;
        d->tg = *t;
        break;
    }
    case GFX2_EXT_3D_DEPTH_STENCIL: {
        const GFX2_3dDepthStencil *s = record;
        if (h->bytes != sizeof(*s)) return OS32_ERR_INVAL;
        if (cpu && ((s->flags & 24) || ((s->flags & 4) && d->zfmt == GFX2_FMT_Z16) ||
            s->front.fail >= 6 || s->front.zfail >= 6 || s->front.zpass >= 6))
            return OS32_ERR_NOSYS;
        d->ds = *s;
        break;
    }
    case GFX2_EXT_3D_BLEND: {
        const GFX2_3dBlend *b = record;
        if (h->bytes != sizeof(*b)) return OS32_ERR_INVAL;
        if (cpu && ((b->flags & 4) || b->src_rgb != b->src_a || b->dst_rgb != b->dst_a ||
            b->eq_rgb != b->eq_a || (b->eq_rgb && b->eq_rgb != 3) ||
            b->src_rgb >= 11 || b->dst_rgb >= 11)) return OS32_ERR_NOSYS;
        d->bl = *b;
        break;
    }
    default: return OS32_ERR_INVAL;
    }
    if (d->open) {
        int raster = h->code == GFX2_EXT_3D_TARGET && d->route == G3D_ROUTE_FIXED &&
                     d->caps.vs_version == 1;
        if (h->bytes + (raster ? sizeof(d->rs) : 0) > GFX2_LIST_MAX - d->used)
            return g3d_e_flush(d);
        emit(d, h);
        if (raster) emit(d, &d->rs.h);
    }
    return 0;
}

static int lock_color(G3D *d)
{
    if (!d->sw.color) {
        void *va;
        TRY(kapi->gfx2_lock(output(d), 0, &va, &d->sw.pitch));
        d->sw.color = va;
    }
    return 0;
}

static u32 format(G3D *d, u32 id)
{
    if (id == G3D_TARGET_COLOR) return d->fmt;
    if (id == G3D_TARGET_DEPTH) return d->zfmt;
    return id ? d->obj[id-1].spec.fmt : 0;
}

int g3d_e_clear(G3D *d, u32 mask, u32 argb, float depth, u32 stencil)
{
    if (!d || !mask || (mask & ~0xf3u)) return OS32_ERR_INVAL;
    u32 z = format(d, d->tg.depth.sid);
    if (!z) mask &= ~3u;
    if (z == GFX2_FMT_Z16) mask &= ~2u;
    u32 channels = 0;
    for (u32 i = 0; i < min_u(d->tg.ncolor, 4); ++i) {
        u32 f = format(d, d->tg.color[i].sid);
        if (f) channels |= 0x70;
        if (f == GFX2_FMT_ARGB8888 || f == GFX2_FMT_ARGB1555 || f == GFX2_FMT_ARGB4444 ||
            f == GFX2_FMT_RGBA16F || f == GFX2_FMT_RGBA32F) channels |= 0x80;
    }
    mask &= channels | 3;
    if (!mask) return 0;
    depth = depth > 1 ? 1 : depth < 0 ? 0 : depth;
    u32 value = (int)(depth * (z == GFX2_FMT_Z16 ? 65535.0 : 16777215.0) + 0.5);
    if (!d->route) {
        TRY(lock_color(d));
        return g3d_sw_clear(d, mask, argb, value, stencil & 255);
    }
    GFX2_3dClear c = {HEADER(GFX2_EXT_3D_CLEAR, GFX2_3dClear), mask, argb, value, stencil & 255};
    TRY(room(d, sizeof(c), 1));
    emit(d, &c.h);
    return 0;
}

static int vertex_space(G3D *d, u32 bytes)
{
    if (d->vpos + bytes > VB_BYTES) {
        u32 next = (d->vb + 1) % d->vb_n;
        if (d->vb_used & (1u << next)) {
            TRY(g3d_e_flush(d));
            begin(d, 1);
        } else {
            d->vb = next;
            d->vpos = 0;
        }
    }
    if (!(d->vb_locked & (1u << d->vb))) {
        void *va;
        u32 pitch;
        TRY(kapi->gfx2_lock(d->vb_sid[d->vb], GFX2_LOCK_DISCARD, &va, &pitch));
        d->vb_va = va;
        d->vb_locked |= 1u << d->vb;
    }
    d->vb_used |= 1u << d->vb;
    return 0;
}

struct draw_source {
    const void *v;
    const unsigned short *index;
    u32 n, count, prim, stride, indexed, flat;
};

static u32 vertex_number(const struct draw_source *s, u32 start, u32 i)
{
    /* 分割した扇の中心と、折れ線に直した輪の終点は元の先頭。 */
    u32 pos = start + i;
    if ((s->prim == GFX2_PRIM_TRIFAN && !i) || pos == s->count) pos = 0;
    return s->index ? s->index[pos] : pos;
}

static void emit_transform(G3D *d, u32 model)
{
    if (model != d->tl_on) {
        GFX2_3dProgram p = {.h={GFX2_EXT_3D_PROGRAM, PROGRAM_BYTES}, .stage=1, .lang=model ? 2 : 0};
        append(d, &p, PROGRAM_BYTES);
        d->tl_on = model;
    }
    if (!model || !d->tl_dirty) return;
    u32 count = 10 + 3 * d->nlight;
    GFX2_3dConstant c = {.h={GFX2_EXT_3D_CONSTANT, CONST_BYTES(count)}, .count=count};
    append(d, &c, CONST_BYTES(0));
    append(d, d->mvp.m, 64);
    append(d, d->mv.m, 48);
    append(d, d->mat.ambient, 16);
    append(d, d->mat.diffuse, 16);
    append(d, d->mat.specular, 12);
    append(d, &d->mat.power, 4);
    for (u32 i = 0; i < d->nlight; ++i) {
        const G3D_Light *l = &d->light[i];
        float kind = l->kind ? 1.0f : 0.0f, zero = 0;
        append(d, l->pos, 12);
        append(d, &kind, 4);
        append(d, l->color, 12);
        append(d, &l->range, 4);
        append(d, l->ambient, 12);
        append(d, &zero, 4);
    }
    d->tl_dirty = 0;
}

static void copy_le32(void *dst, const void *src, u32 bytes)
{
    if (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) memcpy(dst, src, bytes);
    else {
        const u32 *in = src;
        u32 *out = dst;
        for (u32 i = 0; i < bytes / 4; ++i) out[i] = g3d_le32(in[i]);
    }
}

static int draw_chunk(G3D *d, const struct draw_source *s, u32 start, u32 count, u32 header)
{
    u32 n = s->indexed ? s->n : count;
    u32 bytes = n * s->stride, total = bytes + (s->indexed ? ((count * 2 + 3) & ~3u) : 0);
    u32 sid = 0, off = 0;
    if (d->vb_n) {
        TRY(vertex_space(d, total));
        sid = d->vb_sid[d->vb];
        off = d->vpos;
        d->vpos += total;
    }
    /* vertex_space が束を出し直した後で変換を選ぶ。 */
    if (s->stride == 44 && d->caps.vs_version == 1)
        d->used += g3d_vs_emit(d, d->list + d->used);
    else if (d->caps.vs_version) emit_transform(d, s->stride == 44);
    u32 size = header + (sid ? 0 : bytes);
    GFX2_3dVertex *v = append(d, NULL, size);
    v->h = (GFX2_ExtHeader){GFX2_EXT_3D_VERTEX, size};
    v->n = attr_count(d, s->stride);
    v->inline_words = sid ? 0 : bytes / 4;
    vertex_attrs(d, v->a, sid, off, s->stride);
    unsigned char *dst = sid ? d->vb_va + off : (unsigned char *)v + header;
    float bias = (int)d->caps.y_bias_256 / 256.0f;
    const G3D_TLV *tlv = s->v;
    u32 at[3], group = g3d_size(s->flat);
    if (s->stride == 44 && (s->indexed || !s->index)) {
        const G3D_Vertex *m = s->v;
        u32 from = s->indexed ? 0 : start;
        copy_le32(dst, m + (s->prim == GFX2_PRIM_TRIFAN ? 0 : from), 44);
        copy_le32(dst + 44, m + from + 1, (n - 1) * 44);
    } else for (u32 i = 0; i < n; ++i) {
        if (s->stride == 44) {
            const G3D_Vertex *model = s->v;
            copy_le32(dst + i * s->stride, &model[vertex_number(s, start, i)], s->stride);
            continue;
        }
        G3D_TLV p;
        if (s->flat) {
            u32 j = i % group;
            if (!j) {
                u32 pos = s->flat == s->prim ? start + i : (start + i) / group;
                g3d_primitive(s->flat, s->index, pos, at);
            }
            p = tlv[at[j]];
            p.color = tlv[at[group - 1]].color;
            p.spec = tlv[at[group - 1]].spec;
        } else p = tlv[s->indexed ? i : vertex_number(s, start, i)];
        p.y += bias;
        u32 words[10];
        memcpy(words, &p, s->stride);
        if (sid)
            for (u32 j = 0; j < s->stride / 4; ++j) words[j] = g3d_le32(words[j]);
        memcpy(dst + i * s->stride, words, s->stride);
    }
    GFX2_3dDraw r = {.h=HEADER(GFX2_EXT_3D_DRAW, GFX2_3dDraw), .prim=s->prim, .count=count};
    if (s->indexed) {
        u32 offset = bytes + (count & 1) * 2;
        unsigned short *idx = (void *)(dst + offset);
        if (s->stride == 44 && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) {
            memcpy(idx, s->index + start, count * 2);
            if (s->prim == GFX2_PRIM_TRIFAN) idx[0] = s->index[0];
        } else for (u32 i = 0; i < count; ++i) idx[i] = g3d_le16(vertex_number(s, start, i));
        r.index_sid = sid;
        r.index_off = off + offset;
        r.index_bits = 16;
    }
    emit(d, &r.h);
    return 0;
}

static int draw_chunks(G3D *d, struct draw_source src, u32 group)
{
    u32 prim = src.prim, count = src.count;
    u32 header = offsetof(GFX2_3dVertex, a) + attr_count(d, src.stride) * sizeof(GFX2_3dAttr);
    u32 fixed = header + sizeof(GFX2_3dDraw);
    if (src.stride == 44 && d->caps.vs_version == 1) fixed += G3D_VS_BYTES;
    else if (d->caps.vs_version)
        fixed += PROGRAM_BYTES + (src.stride == 44 ? CONST_BYTES(10 + 3 * d->nlight) : 0);
    u32 limit = min_u(min_u(6000, VB_BYTES / src.stride), d->caps.max_prim);
    if (src.indexed) limit = min_u(src.stride == 44 ? d->caps.max_prim : limit, d->caps.max_index);
    u32 inline_size = d->vb_n ? 0 : src.stride;
    if (inline_size) limit = min_u(limit, d->caps.max_inline_words / (src.stride / 4));
    for (u32 start = 0; start < count;) {
        u32 left = count - start;
        u32 need = prim >= 8 ? left : prim == 6 ? min_u(left, 4) :
                   prim == 7 ? 3 : src.prim == 4 || prim == 3 ? 2 : group;
        if (need > limit) return OS32_ERR_NOSYS;
        TRY(room(d, fixed + need * inline_size, 1));
        u32 chunk = limit;
        if (inline_size) chunk = min_u(chunk, (GFX2_LIST_MAX - d->used - fixed) / inline_size);
        if (chunk < need) return OS32_ERR_NOSYS;
        if (src.prim == 3 && left > chunk) {
            src.prim = GFX2_PRIM_LINE_STRIP;
            ++count;
            ++left;
        }
        chunk = min_u(chunk, left);
        chunk -= chunk % group;
        if (prim == GFX2_PRIM_TRISTRIP && chunk < left) chunk &= ~1u;
        TRY(draw_chunk(d, &src, start, chunk, header));
        if (chunk == left) break;
        start += chunk;
        if (src.prim == GFX2_PRIM_LINE_STRIP) --start;
        if (prim == GFX2_PRIM_TRISTRIP || prim == GFX2_PRIM_TRIFAN) start -= 2;
    }
    return 0;
}

int g3d_e_draw_model(G3D *d, u32 prim, const G3D_Vertex *v, u32 n,
                     const unsigned short *index, u32 count)
{
    u32 group = prim == GFX2_PRIM_LINES ? 2 : prim == GFX2_PRIM_TRIANGLES ? 3 : 1;
    struct draw_source src = {v, index, n, count - count % group, prim, 44, 0, 0};
    if (d->caps.vs_version == 1 && index && d->caps.gart_bytes && n <= VB_BYTES / 44) {
        unsigned long long bytes = n * 44 + 2ULL * src.count;
        src.indexed = bytes + 4 <= VB_BYTES && bytes < 44ULL * src.count;
    }
    return draw_chunks(d, src, group);
}

int g3d_e_draw_tlv(G3D *d, u32 prim, const G3D_TLV *v, u32 n, const unsigned short *index, u32 ni)
{
    if (!d || !v || !n || (index && !ni) || !prim || prim > 10) return OS32_ERR_INVAL;
    /* draw が投影した束の番号は変換前に検査済み。書き出す時に直接展開し、
     * クリップした束と同じ頂点列を装置に渡す。 */
    int projected = v == d->tl;
    if (index && !projected)
        for (u32 i = 0; i < ni; ++i)
            if (index[i] >= n) return OS32_ERR_INVAL;
    if (!d->route && (prim == 3 || prim > 7)) return OS32_ERR_NOSYS;
    u32 count = index ? ni : n;
    u32 group = prim == GFX2_PRIM_LINES ? 2 : prim == GFX2_PRIM_TRIANGLES ? 3 : 1;
    count -= count % group;
    if (count < (prim == 1 ? 1u : prim <= 4 ? 2u : 3u)) return 0;
    if (!d->route) {
        TRY(lock_color(d));
        return g3d_sw_draw(d, prim, v, index ? n : count, index, index ? count : 0);
    }
    u32 flat = 0;
    if (d->caps.vs_version == 2 && (d->rs.flags & GFX2_RS_FLAT)) {
        if (prim == 3 || prim >= 8) return OS32_ERR_NOSYS;
        flat = prim;
        group = g3d_size(prim);
        prim = group == 3 ? GFX2_PRIM_TRIANGLES : group;
        if (flat != prim) count = (count - group + 1) * group;
    }
    struct draw_source src = {v, index, n, count, prim, d->tx[1].sid ? 40 : 32,
                              !projected && !flat && index && n <= 6000 && d->caps.gart_bytes, flat};
    return draw_chunks(d, src, group);
}

static struct g3d_obj *available(G3D *d)
{
    for (int i = 0; i < G3D_MAX_OBJECTS; ++i)
        if (!d->obj[i].kind) return &d->obj[i];
    return NULL;
}

static int sw_texture(struct g3d_obj *o)
{
    GFX2_SurfaceSpec *s = &o->spec;
    u32 w = s->w, h = s->h;
    if (s->shape || s->d != 1 || s->samples != 1 || s->tiling || s->usage != GFX2_USE_TEXTURE ||
        !w || !h || w > 1024 || h > 1024 || (w & (w-1)) || (h & (h-1)) ||
        !s->levels || s->levels > 11 || !((w | h) >> (s->levels - 1))) return OS32_ERR_NOSYS;
    switch (s->fmt) {
    case GFX2_FMT_RGB565: case GFX2_FMT_XRGB1555: case GFX2_FMT_ARGB1555:
    case GFX2_FMT_ARGB4444: case GFX2_FMT_XRGB8888: case GFX2_FMT_ARGB8888:
    case GFX2_FMT_L8: break;
    default: return OS32_ERR_NOSYS;
    }
    for (int i = 0; i < s->levels; ++i) {
        u32 bytes = dim(w, i) * dim(h, i) * 4;
        o->level[i] = kapi->mem_alloc(bytes);
        if (!o->level[i]) return OS32_ERR_NOSPC;
        memset(o->level[i], 0, bytes);
    }
    return 0;
}

int g3d_e_texture(G3D *d, const GFX2_SurfaceSpec *spec, u32 *id)
{
    if (!d || !spec || !id || spec->zero[0] || spec->zero[1] || spec->zero[2]) return OS32_ERR_INVAL;
    struct g3d_obj *o = available(d);
    if (!o) return OS32_ERR_NOSPC;
    o->spec = *spec;
    o->spec.pool = spec->shape == GFX2_SHAPE_BUFFER && d->caps.gart_bytes ?
                   GFX2_POOL_GART : GFX2_POOL_VRAM;
    int rc = d->route ? surface(d, o->spec, &o->sid, &o->layout) : sw_texture(o);
    if (rc) return first(rc, destroy(o));
    o->kind = 1;
    *id = o - d->obj + 1;
    return 0;
}

static int fragment(G3D *d, struct g3d_obj *o)
{
    o->slot_bytes = (o->head.words * 4 + 63) & ~63u;
    TRY(buffer(d, GFX2_POOL_VRAM, 16 * o->slot_bytes, &o->sid));
    void *va;
    u32 pitch;
    TRY(kapi->gfx2_lock(o->sid, 0, &va, &pitch));
    o->va = va;
    for (u32 i = 0; i < o->head.words; ++i) ((u32 *)va)[i] = g3d_le32(o->code[i]);
    return 0;
}

int g3d_e_program(G3D *d, const GFX2_3dProgram *head, const u32 *code,
                  const G3D_AsmConst *consts, u32 nconst, u32 *id)
{
    if (!d) return OS32_ERR_INVAL;
    if (d->route != G3D_ROUTE_PROGRAM) return OS32_ERR_NOSYS;
    if (!head || !code || !id || (nconst && !consts) || nconst > ~0ul / sizeof(*consts) ||
        head->lang != 1 || head->stage > 1 || !head->words || head->words % 4 ||
        head->words > (head->stage ? 2048u : 16384u)) return OS32_ERR_INVAL;
    struct g3d_obj *o = available(d);
    if (!o) return OS32_ERR_NOSPC;
    memcpy(&o->head, head, PROGRAM_BYTES);
    o->code = kapi->mem_alloc(4 * head->words);
    if (!o->code) return first(OS32_ERR_NOSPC, destroy(o));
    memcpy(o->code, code, 4 * head->words);
    if (nconst) {
        o->consts = kapi->mem_alloc(nconst * sizeof(*consts));
        if (!o->consts) return first(OS32_ERR_NOSPC, destroy(o));
        memcpy(o->consts, consts, nconst * sizeof(*consts));
        o->nconst = nconst;
    }
    int rc = head->stage ? 0 : fragment(d, o);
    if (rc) return first(rc, destroy(o));
    o->kind = 2;
    *id = o - d->obj + 1;
    return 0;
}

int g3d_e_free(G3D *d, u32 id)
{
    if (!object(d, id, 1) && !object(d, id, 2)) return OS32_ERR_INVAL;
    int rc = g3d_e_flush(d); /* 断られた束は閉じている。物は消す */
    for (int i = 0; i < 16; ++i)
        if (d->tx[i].sid == id) d->tx[i] = (GFX2_3dTexture){0};
    for (int i = 0; i < 2; ++i)
        if (d->prog[i] == id) d->prog[i] = 0;
    for (int i = 0; i < 4; ++i)
        if (d->tg.color[i].sid == id || d->tg.depth.sid == id) d->tg = target;
    return first(rc, destroy(&d->obj[id-1]));
}

static int copy(G3D *d, GFX2_3dRef src, GFX2_3dRef dst, u32 w, u32 h, int shrink)
{
    GFX2_3dCopy c = {.h=HEADER(GFX2_EXT_3D_TARGET, GFX2_3dCopy), .op=1, .filter=shrink, .src=src, .dst=dst,
                     .sw=w, .sh=h, .dw=dim(w, shrink), .dh=dim(h, shrink)};
    TRY(room(d, sizeof(c), 0));
    append(d, &c, sizeof(c)); /* 番号は TARGET と同じでも、sid はもう本物 */
    return g3d_e_flush(d);
}

static int temporary(G3D *d, u32 fmt, u32 w, u32 h, int staging, u32 *sid)
{
    GFX2_SurfaceSpec spec = {.w=w, .h=h, .d=1, .fmt=fmt, .levels=1, .samples=1,
        .pool=staging ? GFX2_POOL_GART : GFX2_POOL_VRAM,
        .usage=staging ? GFX2_USE_STAGING : GFX2_USE_TEXTURE};
    return surface(d, spec, sid, NULL);
}

static u32 pixel_size(u32 fmt)
{
    switch (fmt) {
    case GFX2_FMT_L8: case GFX2_FMT_A8: case GFX2_FMT_INDEX8: return 1;
    case GFX2_FMT_XRGB8888: case GFX2_FMT_ARGB8888: case GFX2_FMT_Z24S8:
    case GFX2_FMT_R32F: case GFX2_FMT_GR16: return 4;
    case GFX2_FMT_RGBA16F: return 8;
    case GFX2_FMT_RGBA32F: return 16;
    default: return 2;
    }
}

static void transfer(unsigned char *dst, const unsigned char *src, u32 bytes, u32 unit)
{
    if (unit == 1 || g3d_le16(1) == 1) {
        memcpy(dst, src, bytes);
        return;
    }
    for (u32 i = 0; i < bytes; i += unit) {
        if (unit == 2) {
            unsigned short v;
            __builtin_memcpy(&v, src+i, 2);
            v = g3d_le16(v);
            __builtin_memcpy(dst+i, &v, 2);
        } else {
            u32 v;
            __builtin_memcpy(&v, src+i, 4);
            v = g3d_le32(v);
            __builtin_memcpy(dst+i, &v, 4);
        }
    }
}

static u32 offset(struct g3d_obj *o, GFX2_3dRef r)
{
    GFX2_SurfaceLevel *l = &o->layout.level[r.level];
    return l->off + r.face * o->layout.face_bytes + r.slice * l->slice_bytes;
}

int g3d_e_upload(G3D *d, u32 id, u32 level, u32 face, u32 slice, const void *pixels, u32 pitch)
{
    struct g3d_obj *o = object(d, id, 1);
    if (!o || !pixels) return OS32_ERR_INVAL;
    GFX2_SurfaceSpec *s = &o->spec;
    if (level >= s->levels || face >= (s->shape == GFX2_SHAPE_CUBE ? 6u : 1u) ||
        slice >= dim(s->d, level)) return OS32_ERR_INVAL;
    u32 fmt = s->fmt, w = dim(s->w, level), h = dim(s->h, level);
    u32 unit = pixel_size(fmt), bytes = unit * w, rows = h;
    if (s->shape == GFX2_SHAPE_BUFFER) {
        bytes = s->bytes;
        unit = 1;
    } else if (fmt >= GFX2_FMT_DXT1 && fmt <= GFX2_FMT_DXT5) {
        unit = 1;
        bytes = ((w + 3) / 4) * (fmt == GFX2_FMT_DXT1 ? 8 : 16);
        rows = (h + 3) / 4;
    } else if (fmt == GFX2_FMT_RGBA16F || fmt == GFX2_FMT_GR16) unit = 2;
    else if (fmt == GFX2_FMT_RGBA32F) unit = 4;
    if (pitch < bytes || (rows > 1 && pitch > (~0ul - bytes) / (rows - 1))) return OS32_ERR_INVAL;
    if (!d->route) {
        g3d_sw_upload(d, o, level, pixels, pitch);
        return 0;
    }
    TRY(g3d_e_flush(d));
    GFX2_3dRef r = {o->sid, level, face, slice};
    u32 sid = o->sid, stride;
    int raw = o->layout.flags & GFX2_LAYOUT_RAW;
    if (raw) TRY(temporary(d, fmt, w, h, 1, &sid));
    void *va;
    int rc = kapi->gfx2_lock(sid, raw ? GFX2_LOCK_DISCARD : 0, &va, &stride);
    if (!rc) {
        unsigned char *dst = va;
        if (!raw) {
            dst += offset(o, r);
            stride = o->layout.level[level].pitch;
        }
        for (u32 y = 0; y < rows; ++y)
            transfer(dst + y * stride, (const unsigned char *)pixels + y * pitch, bytes, unit);
        rc = kapi->gfx2_unlock(sid);
    }
    if (!raw) return rc;
    if (!rc) rc = copy(d, (GFX2_3dRef){sid}, r, w, h, 0);
    return first(rc, kapi->gfx2_surface_free(sid));
}

static u32 unpack565(u32 v)
{
    u32 r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    return 0xff000000 | ((r * 8 + (r >> 2)) << 16) | ((g * 4 + (g >> 4)) << 8) |
           (b * 8 + (b >> 2));
}

static u32 read_pixel(const unsigned char *p, u32 size)
{
    if (size == 1) return *p;
    if (size == 2) return g3d_le16(*(const unsigned short *)p);
    return g3d_le32(*(const u32 *)p);
}

static void downsample(unsigned char *dst, unsigned char *src, u32 stride, u32 size, u32 w, u32 h)
{
    u32 nx = min_u(w, 2), ny = min_u(h, 2), samples = nx * ny;
    for (u32 y = 0; y < dim(h, 1); ++y) {
        for (u32 x = 0; x < dim(w, 1); ++x) {
            u32 sum[4] = {0}, value = 0;
            for (u32 j = 0; j < ny; ++j)
                for (u32 i = 0; i < nx; ++i) {
                    u32 p = read_pixel(src + (2*y+j)*stride + (2*x+i)*size, size);
                    if (size == 2) {
                        sum[0] += p & 31;
                        sum[1] += (p >> 5) & 63;
                        sum[2] += p >> 11;
                    } else {
                        for (u32 k = 0; k < size; ++k) sum[k] += (p >> (8*k)) & 255;
                    }
                }
            for (int k = 0; k < 4; ++k) sum[k] = (sum[k] + samples/2) / samples;
            if (size == 2) *(unsigned short *)dst = sum[0] | (sum[1] << 5) | (sum[2] << 11);
            else {
                for (u32 k = 0; k < size; ++k) value |= sum[k] << (8*k);
                if (size == 1) *dst = value;
                else *(u32 *)dst = value;
            }
            dst += size;
        }
    }
}

static int small_level(G3D *d, u32 id, struct g3d_obj *o, GFX2_3dRef src, u32 w, u32 h)
{
    int raw = o->layout.flags & GFX2_LAYOUT_RAW;
    u32 sid = o->sid, stride, size = pixel_size(o->spec.fmt);
    u32 pitch = dim(w, 1) * size;
    int rc = 0;
    if (raw) {
        TRY(temporary(d, o->spec.fmt, w, h, 0, &sid));
        rc = copy(d, src, (GFX2_3dRef){sid}, w, h, 0);
    }
    void *va, *pixels = NULL;
    if (!rc) rc = kapi->gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &stride);
    if (!rc) {
        pixels = kapi->mem_alloc(pitch * dim(h, 1));
        if (!pixels) rc = OS32_ERR_NOSPC;
        else downsample(pixels, (unsigned char *)va + (raw ? 0 : offset(o, src)),
                        raw ? stride : o->layout.level[src.level].pitch, size, w, h);
        rc = first(rc, kapi->gfx2_unlock(sid));
    }
    if (raw) rc = first(rc, kapi->gfx2_surface_free(sid));
    if (!rc) rc = g3d_e_upload(d, id, src.level+1, src.face, 0, pixels, pitch);
    release(pixels);
    return rc;
}

int g3d_e_mipmaps(G3D *d, u32 id)
{
    struct g3d_obj *o = object(d, id, 1);
    if (!o) return OS32_ERR_INVAL;
    if (!d->route) return g3d_sw_mipmaps(d, id);
    GFX2_SurfaceSpec *s = &o->spec;
    if (s->shape > GFX2_SHAPE_CUBE || (s->fmt != GFX2_FMT_RGB565 && s->fmt != GFX2_FMT_L8 &&
        s->fmt != GFX2_FMT_XRGB8888 && s->fmt != GFX2_FMT_ARGB8888)) return OS32_ERR_NOSYS;
    TRY(g3d_e_flush(d));
    for (u32 l = 1; l < s->levels; ++l) {
        u32 w = dim(s->w, l-1), h = dim(s->h, l-1);
        for (u32 f = 0; f < (s->shape ? 6u : 1u); ++f) {
            GFX2_3dRef src = {o->sid, l-1, f, 0}, dst = {o->sid, l, f, 0};
            int rc = copy(d, src, dst, w, h, 1);
            if (rc == OS32_ERR_NOSYS) TRY(small_level(d, id, o, src, w, h));
            else if (rc) return rc;
        }
    }
    return 0;
}

static int finish(G3D *d)
{
    if (!d->route) return g3d_e_flush(d);
    if (d->index_hw || (d->mid_sid && !d->mid)) {
        TRY(d->line_sid ? copy(d, (GFX2_3dRef){d->color_sid}, (GFX2_3dRef){d->line_sid},
                               d->w, d->h, 0) : g3d_e_flush(d));
        GFX2_Op op = download(d, output(d));
        u32 done, fence;
        return kapi->gfx2_submit(d->a, &op, 1, d->ag, &done, &fence);
    }
    return copy(d, (GFX2_3dRef){d->color_sid}, (GFX2_3dRef){output(d)}, d->w, d->h, 0);
}

static unsigned char nearest(G3D *d, u32 key)
{
    u32 rgb = unpack565(key), best = ~0ul;
    for (u32 i = 0; i < d->colors; ++i) {
        u32 distance = 0;
        for (int shift = 0; shift < 24; shift += 8) {
            int delta = (int)((rgb >> shift) & 255) - (int)((d->pal[i] >> shift) & 255);
            distance += delta * delta;
        }
        if (distance < best) {
            best = distance;
            d->lut[key] = i;
        }
    }
    d->lut_ok[key] = 1;
    return d->lut[key];
}

static inline u32 palette_index(G3D *d, u32 key)
{
    return d->lut_ok[key] ? d->lut[key] : nearest(d, key);
}

static void indexed_row(G3D *d, const unsigned char *src, unsigned char *dst)
{
    u32 n = d->w;
    while (n >= 4) {
        u32 a, b;
        __builtin_memcpy(&a, src, 4);
        __builtin_memcpy(&b, src + 4, 4);
        a = g3d_le32(a);
        b = g3d_le32(b);
        u32 pixels = palette_index(d, a & 0xffff);
        pixels |= palette_index(d, a >> 16) << 8;
        pixels |= palette_index(d, b & 0xffff) << 16;
        pixels |= palette_index(d, b >> 16) << 24;
        pixels = g3d_le32(pixels);
        __builtin_memcpy(dst, &pixels, 4);
        src += 8;
        dst += 4;
        n -= 4;
    }
    for (; n; --n, src += 2) {
        unsigned short pixel;
        __builtin_memcpy(&pixel, src, 2);
        *dst++ = palette_index(d, g3d_le16(pixel));
    }
}

static int indexed_frame(G3D *d, u32 sid)
{
    u32 pal[256], sp, dp;
    void *src, *dst;
    TRY(kapi->gfx2_palette_get(d->a, 0, d->colors, pal));
    if (!same(pal, d->pal, d->colors * 4)) {
        memcpy(d->pal, pal, d->colors * 4);
        memset(d->lut_ok, 0, RGB565_COLORS);
    }
    TRY(kapi->gfx2_lock(d->mid_sid, GFX2_LOCK_READONLY, &src, &sp));
    int rc = kapi->gfx2_lock(sid, GFX2_LOCK_DISCARD, &dst, &dp);
    if (!rc) {
        for (u32 y = 0; y < d->h; ++y)
            indexed_row(d, (unsigned char *)src + y*sp, (unsigned char *)dst + y*dp);
        rc = kapi->gfx2_unlock(sid);
    }
    return first(rc, kapi->gfx2_unlock(d->mid_sid));
}

int g3d_e_frame(G3D *d, u32 *sid)
{
    if (!d || !sid) return OS32_ERR_INVAL;
    TRY(finish(d));
    if (d->mid_sid) TRY(indexed_frame(d, d->present_sid));
    *sid = d->present_sid;
    return 0;
}

static int copy_to_draw(G3D *d, GXSurface *screen, GXRect dst, GXRect src)
{
    u32 a, ag, sid, sg;
    TRY(d->host->ident(d->gx, screen, &a, &ag, &sid, &sg));
    /* 先に積んだ 2D を出す。COPY 単独なら、HAL が断っても描画を再提出せずに済む。 */
    TRY(d->host->flush(d->gx));
    struct {
        GFX2_ExtList list;
        GFX2_3dCopy copy;
    } cmd = {
        .list={.h={GFX2_EXT_LIST, sizeof(cmd)}},
        .copy={.h=HEADER(GFX2_EXT_3D_TARGET, GFX2_3dCopy), .op=1,
               .src={d->color_sid}, .dst={sid},
               .sx=src.x, .sy=src.y, .sw=src.w, .sh=src.h,
               .dx=dst.x, .dy=dst.y, .dw=dst.w, .dh=dst.h}
    };
    return kapi->gfx2_extended(d->a, d->ag, &cmd.list.h);
}

int g3d_e_present(G3D *d, int x, int y)
{
    if (!d) return OS32_ERR_INVAL;
    GXSurface *screen;
    const G3D_Host *host = d->host;
    u32 sid, colors;
    TRY(host->screen(d->gx, &screen));
    int direct = d->route && d->screen_fmt != GFX2_FMT_INDEX8;
    TRY(direct ? g3d_e_flush(d) : g3d_e_frame(d, &sid));
    int w, h;
    TRY(host->screen_info(d->gx, &w, &h, &colors));
    if (x >= w || y >= h || x <= -(int)d->w || y <= -(int)d->h) return 0;
    GXRect dst = {x < 0 ? 0 : x, y < 0 ? 0 : y, 0, 0};
    dst.w = min_u(w - dst.x, d->w - (dst.x - x));
    dst.h = min_u(h - dst.y, d->h - (dst.y - y));
    GXRect src = {dst.x - x, dst.y - y, dst.w, dst.h};
    if (direct) {
        int rc = copy_to_draw(d, screen, dst, src);
        if (rc != OS32_ERR_NOSYS) return rc ? rc : host->present(d->gx, &dst);
        TRY(g3d_e_frame(d, &sid));
    }
    TRY(host->copy(screen, dst, d->present, src, NULL));
    return host->present(d->gx, &dst);
}

int g3d_e_read(G3D *d, int x, int y, int w, int h, u32 *argb)
{
    if (!d || !argb || x < 0 || y < 0 || w <= 0 || h <= 0 ||
        x > (int)d->w - w || y > (int)d->h - h) return OS32_ERR_INVAL;
    TRY(d->index_hw ? g3d_e_flush(d) : finish(d));
    u32 sid = d->index_hw ? d->color_sid : output(d);
    void *va;
    u32 pitch, size = pixel_size(d->fmt);
    TRY(kapi->gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch));
    for (int j = 0; j < h; ++j) {
        unsigned char *row = (unsigned char *)va + (y+j)*pitch + x*size;
        for (int i = 0; i < w; ++i) {
            u32 v = read_pixel(row + i*size, size);
            *argb++ = size == 2 ? unpack565(v) : v | 0xff000000;
        }
    }
    return kapi->gfx2_unlock(sid);
}
