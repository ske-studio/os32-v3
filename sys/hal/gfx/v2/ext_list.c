/* HAL v2 extended command lists. */
#include "extended.h"
#include "os32_kapi_shared.h"
#include "endian_le.h"

#include "gfx2_3d.h"
#include "layer_private.h"
#include "arch_cpu.h"
#include "paging.h"
#include "kmalloc.h"
#include "os32_gfx2_mpeg.h"
#include "lib/gfx2_video.h"

struct list_scan {
    const struct gfx2_ext_caller *caller;
    struct gfx2_adapter *a;
    struct gfx2_ext x;
    struct gfx2_ext_ref *refs;
    const GFX2_3dCopy *copy;
    struct gfx2_binding *draw;
    u32 taken, open, queries;
    bool results, commands;
};

static int bind_surface(struct list_scan *l, unsigned long *sid, u32 access)
{
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(*sid, l->caller->access.owner, &rc);
    if (!s) return rc;
    /* 単独の等倍 COPY の書き先だけ DRAW を許す。実面に書きの fence を付ける。 */
    if (s->role == GFX2_ROLE_DRAW && l->copy && sid == &l->copy->dst.sid) {
        if (s->adapter != l->a->index) return OS32_ERR_INVAL;
        if (display_busy(s->sid)) return OS32_ERR_BUSY;
        rc = gfx2_binding_get(l->a, s->head, &l->draw);
        if (rc) return rc;
        if (l->draw->alias != s) return OS32_ERR_STALE;
        s = l->draw->backing;
        if (!s) return OS32_ERR_NOSYS;
    }
    u32 i = 0;
    while (i < l->x.nref && l->refs[i].s != s) i++;
    if (i < l->x.nref) goto found;
    if (s->adapter != l->a->index || (s->flags & GFX2_SF_ALIAS)) return OS32_ERR_INVAL;
    if (display_busy(s->sid) || layer_raw_busy(l->a, s) ||
        s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW) return OS32_ERR_BUSY;
    if (s->state != GFX2_ST_IDLE) return OS32_ERR_STALE;
    if (i == GFX2_LIST_SURFACES) return OS32_ERR_INVAL;
    l->refs[l->x.nref++] = (struct gfx2_ext_ref){.s = s};
found:
    l->refs[i].access |= access;
    *sid = i + 1;
    return 0;
}

static bool depth_format(u32 fmt)
{
    return fmt == GFX2_FMT_Z16 || fmt == GFX2_FMT_Z24S8;
}

static int bind_image(struct list_scan *l, GFX2_3dRef *r, u32 access)
{
    int rc = bind_surface(l, &r->sid, access);
    if (rc) return rc;
    const struct gfx2_surf *s = gfx2_ext_surf(&l->x, r->sid);
    if (s->shape == GFX2_SHAPE_BUFFER || r->level >= s->levels ||
        r->face >= (s->shape == GFX2_SHAPE_CUBE ? 6u : 1u)) return OS32_ERR_INVAL;
    u32 slices = s->shape == GFX2_SHAPE_VOLUME ? s->d >> r->level : 1;
    return r->slice < (slices ? slices : 1) ? 0 : OS32_ERR_INVAL;
}

static int target_record(struct list_scan *l, GFX2_3dTarget *t)
{
    if (t->ncolor > 4 || t->ncolor > l->a->caps.max_rt || (!t->ncolor && !t->depth.sid))
        return OS32_ERR_INVAL;
    for (u32 i = t->ncolor; i < 4; i++)
        if (t->color[i].sid) return OS32_ERR_INVAL;
    const struct gfx2_surf *first = NULL;
    u32 w = 0, h = 0;
    for (u32 i = 0; i < t->ncolor + !!t->depth.sid; i++) {
        bool depth = i == t->ncolor;
        GFX2_3dRef *r = depth ? &t->depth : &t->color[i];
        int rc = bind_image(l, r, GFX2_CPU_W);
        if (rc) return rc;
        const struct gfx2_surf *s = gfx2_ext_surf(&l->x, r->sid);
        if (!(s->usage & GFX2_USE_TARGET) || depth != depth_format(s->fmt)) return OS32_ERR_INVAL;
        u32 rw, rh;
        gfx2_3d_ref_size(&l->x, r, &rw, &rh);
        if (!first) {
            first = s;
            w = rw;
            h = rh;
        } else if (rw != w || rh != h || first->samples != s->samples ||
                   first->tiling != s->tiling || (!depth && first->raw != s->raw) ||
                   (depth ? gfx2_fmt_bytes(first->fmt) != gfx2_fmt_bytes(s->fmt) :
                            first->fmt != s->fmt)) return OS32_ERR_INVAL;
    }
    return 0;
}

static bool copy_rect(const struct gfx2_ext *x, const GFX2_3dRef *r, i64 px, i64 py,
                      u32 w, u32 h)
{
    u32 width, height, fmt = gfx2_ext_surf(x, r->sid)->fmt;
    gfx2_3d_ref_size(x, r, &width, &height);
    if (px < 0 || py < 0 || !w || !h || px + w > width || py + h > height) return false;
    if (fmt < GFX2_FMT_DXT1 || fmt > GFX2_FMT_DXT5) return true;
    return !((px | py) & 3) && (!(w & 3) || px + w == width) && (!(h & 3) || py + h == height);
}

static int copy_record(struct list_scan *l, GFX2_3dCopy *c)
{
    if (c->filter > 1) return OS32_ERR_INVAL;
    GFX2_3dRef *src = &c->src, *dst = &c->dst;
    int rc = bind_image(l, src, GFX2_CPU_R);
    if (l->x.bytes == sizeof(GFX2_ExtList) + sizeof(*c) && !c->filter &&
        c->sw == c->dw && c->sh == c->dh) l->copy = c;
    if (!rc) rc = bind_image(l, dst, GFX2_CPU_W);
    if (rc) return rc;
    const struct gfx2_surf *s = gfx2_ext_surf(&l->x, src->sid);
    const struct gfx2_surf *d = gfx2_ext_surf(&l->x, dst->sid);
    if (s->pool == GFX2_POOL_SYSMEM || d->pool != GFX2_POOL_VRAM || s->fmt != d->fmt ||
        !copy_rect(&l->x, src, c->sx, c->sy, c->sw, c->sh) ||
        !copy_rect(&l->x, dst, c->dx, c->dy, c->dw, c->dh)) return OS32_ERR_INVAL;
    if (s == d && src->level == dst->level && src->face == dst->face && src->slice == dst->slice &&
        c->sx < (i64)c->dx + c->dw && c->dx < (i64)c->sx + c->sw &&
        c->sy < (i64)c->dy + c->dh && c->dy < (i64)c->sy + c->sh) return OS32_ERR_INVAL;
    if (c->sw != c->dw || c->sh != c->dh) {
        if (s->samples != 1 || d->samples != 1 ||
            (s->fmt != GFX2_FMT_RGB565 && s->fmt != GFX2_FMT_XRGB8888 &&
             s->fmt != GFX2_FMT_ARGB8888 && s->fmt != GFX2_FMT_L8)) return OS32_ERR_INVAL;
    } else if (s->samples != d->samples) {
        if (d->samples != 1 || depth_format(s->fmt)) return OS32_ERR_INVAL;
    } else if (s->raw && d->raw && depth_format(s->fmt)) return OS32_ERR_INVAL;
    if (s->pool == GFX2_POOL_GART && d->raw) l->refs[src->sid - 1].access |= GFX2_REF_CPU;
    return 0;
}

static bool fixed_vertex(const GFX2_3dVertex *v)
{
    static const u8 slots[] = {0, 3, 4, 8, 9}, offsets[] = {0, 16, 20, 24, 32};
    if (v->n != 4 && v->n != 5) return false;
    u64 base = v->a[0].sid ? v->a[0].offset : 0;
    for (u32 i = 0; i < v->n; i++) {
        const GFX2_3dAttr *a = &v->a[i];
        if (a->slot != slots[i] || a->sid != v->a[0].sid || a->offset != base + offsets[i] ||
            a->stride != v->n * 8 || a->count != (i < 3 ? 4u : 2u) ||
            a->type != (i == 1 || i == 2 ? GFX2_ATTR_BGRA8 : GFX2_ATTR_F32)) return false;
    }
    return true;
}

static int bind_buffer(struct list_scan *l, unsigned long *sid)
{
    int rc = bind_surface(l, sid, GFX2_CPU_R);
    if (rc) return rc;
    const struct gfx2_surf *s = gfx2_ext_surf(&l->x, *sid);
    return s->usage == GFX2_USE_BUFFER && s->pool != GFX2_POOL_SYSMEM ? 0 : OS32_ERR_INVAL;
}

static int vertex_record(struct list_scan *l, GFX2_3dVertex *v)
{
    if (!v->n || v->n > 16 || v->h.bytes != __builtin_offsetof(GFX2_3dVertex, a) +
        24ULL * v->n + 4ULL * v->inline_words) return OS32_ERR_INVAL;
    bool constants = false, embedded = false;
    for (u32 i = 0; i < v->n; i++) {
        GFX2_3dAttr *a = &v->a[i];
        if (a->slot > 15 || (i && a->slot <= v->a[i-1].slot) || a->stride > 255 ||
            a->type > 7 || a->type == 6 || !a->count || a->count > 4 ||
            (a->type == GFX2_ATTR_BGRA8 && a->count != 4)) return OS32_ERR_INVAL;
        if (a->sid) {
            if (!a->stride) return OS32_ERR_INVAL;
            int rc = bind_buffer(l, &a->sid);
            if (rc) return rc;
        } else if (a->stride) embedded = true;
        else {
            constants = true;
            if (a->type != GFX2_ATTR_F32 || a->count != 4 || (a->offset & 3) ||
                a->offset + 16ULL > 4ULL * v->inline_words) return OS32_ERR_INVAL;
        }
    }
    if (embedded) {
        if (!fixed_vertex(v) || v->inline_words > l->a->caps.max_inline_words ||
            v->inline_words % (v->a[0].stride / 4)) return OS32_ERR_INVAL;
    } else if (!constants && v->inline_words) return OS32_ERR_INVAL;
    return 0;
}

static int query_record(struct list_scan *l, GFX2_3dQuery *q)
{
    if ((q->op == 2 && ++l->queries > 32) || q->op > 5 || q->wait > 1) return OS32_ERR_INVAL;
    if (q->op == 5) return 0;
    if (q->id >= 32) return OS32_ERR_INVAL;
    u32 bit = 1u << q->id, owner = l->a->query_owner[q->id];
    if (owner && owner != l->caller->access.owner) return OS32_ERR_INVAL;
    if (q->op == 0 || q->op == 3) {
        if (!q->op) {
            if (l->open) return OS32_ERR_INVAL;
            l->open = bit;
        }
        l->taken |= bit;
    } else {
        if (!owner && !(l->taken & bit)) return OS32_ERR_INVAL;
        if (q->op == 1) {
            if (l->open != bit) return OS32_ERR_INVAL;
            l->open = 0;
        } else if (q->op == 4 && l->open == bit) return OS32_ERR_INVAL;
        else if (q->op == 2 && !check_caller_write_range(&l->caller->access,
                 (void *)(uptr)q->out, sizeof(GFX2_3dResult))) return OS32_ERR_INVAL;
    }
    return 0;
}

static bool stencil_valid(const GFX2_3dStencil *s)
{
    return s->func <= 7 && s->ref <= 255 && s->mask <= 255 && s->wmask <= 255 &&
           s->fail <= 7 && s->zfail <= 7 && s->zpass <= 7;
}

static int bind_mpeg_plane(struct list_scan *l, GFX2_VideoRef *r, u32 access,
                           u32 fmt, u32 w, u32 h)
{
    int rc = bind_surface(l, &r->sid, access);
    if (rc) return rc;
    const struct gfx2_surf *s = gfx2_ext_surf(&l->x, r->sid);
    if (s->fmt != fmt || s->w != w || s->h != h) return OS32_ERR_INVAL;
    return s->gen == r->gen ? 0 : OS32_ERR_STALE;
}

static int bind_mpeg_frames(struct list_scan *l, GFX2_VideoFrame *d, GFX2_VideoFrame src[2])
{
    struct gfx2_video_plane cell[3];
    unsigned n = gfx2_video_planes(d->fmt, d->w, d->h, cell);
    for (int i = 0; i < 3; ++i) {
        GFX2_VideoFrame *f = i ? &src[i-1] : d;
        if (!f->fmt) continue;
        for (unsigned p = 0; p < n; ++p) {
            int rc = bind_mpeg_plane(l, &f->p[p], i ? GFX2_CPU_R : GFX2_CPU_W,
                                     cell[p].fmt, cell[p].w, cell[p].h);
            if (rc) return rc;
        }
    }
    return 0;
}

static int gfx2_ext_list_picture(struct list_scan *l, GFX2_ExtHeader *rec)
{
    GFX2_MpegPicture *m = (void *)rec;
    if (rec->bytes != sizeof(*m) || l->x.bytes != sizeof(GFX2_ExtList) + sizeof(*m))
        return OS32_ERR_INVAL;
    GFX2_VideoFrame *d = &m->dst;
    u32 w = d->w, h = d->h;
    if (m->picture > GFX2_MPEG_PICTURE_BOTTOM || m->refs > 2 || d->fmt != GFX2_VIDEO_FMT_NV12 ||
        !w || !h || w > 65535 || h > 65535 || ((w | h) & 15) || (m->picture && (h & 31)))
        return OS32_ERR_INVAL;
    for (u32 i = 0; i < 2; ++i) {
        const GFX2_VideoFrame *f = &m->src[i];
        if (i < m->refs) {
            if (f->fmt != d->fmt || f->w != w || f->h != h) return OS32_ERR_INVAL;
        } else if (f->fmt) return OS32_ERR_INVAL;
    }
    int rc = bind_mpeg_frames(l, d, m->src);
    if (rc) return rc;
    for (u32 i = 0; i < m->refs; ++i) {
        bool y = m->src[i].p[0].sid == d->p[0].sid;
        bool uv = m->src[i].p[1].sid == d->p[1].sid;
        if ((y || uv) && !(m->picture && y && uv)) return OS32_ERR_INVAL;
    }
    rc = bind_mpeg_plane(l, &m->res_y, GFX2_CPU_R, GFX2_FMT_RGB565, w, h);
    if (!rc) rc = bind_mpeg_plane(l, &m->res_c, GFX2_CPU_R, GFX2_FMT_ARGB8888, w/2, h/2);
    if (!rc) rc = bind_mpeg_plane(l, &m->map, GFX2_CPU_R, GFX2_FMT_ARGB8888, w/16, h);
    if (rc) return rc;
    for (unsigned p = 0; p < 2; ++p) {
        u32 sid = d->p[p].sid;
        if (m->res_y.sid == sid || m->res_c.sid == sid || m->map.sid == sid)
            return OS32_ERR_INVAL;
    }
    return 0;
}

static int bind_block_frames(struct list_scan *l, GFX2_VideoFrame *d, GFX2_VideoFrame src[2])
{
    if (d->fmt < 3 || d->fmt > 5 || !d->w || !d->h || d->w > 65535 ||
        d->h > 65535 || ((d->w | d->h) & 15)) return OS32_ERR_INVAL;
    for (int i = 0; i < 2; ++i) {
        const GFX2_VideoFrame *f = &src[i];
        if (f->fmt && (f->fmt != d->fmt || f->w != d->w || f->h != d->h))
            return OS32_ERR_INVAL;
    }
    return bind_mpeg_frames(l, d, src);
}

static int gfx2_ext_list_run(struct list_scan *l, GFX2_ExtHeader *rec)
{
    GFX2_MpegRun *m = (void *)rec;
    if (rec->bytes != sizeof(*m) || l->x.bytes != sizeof(GFX2_ExtList) + sizeof(*m) ||
        m->picture > GFX2_MPEG_PICTURE_BOTTOM) return OS32_ERR_INVAL;
    int rc = bind_block_frames(l, &m->dst, m->src);
    if (rc) return rc;
    if (!m->count) {
        const GFX2_ExtList *list = (const void *)l->x.rec;
        if (list->check != 1 || m->data.sid || m->data.gen || m->words) return OS32_ERR_INVAL;
        return 0;
    }
    rc = bind_surface(l, &m->data.sid, GFX2_CPU_R | GFX2_REF_CPU);
    if (rc) return rc;
    const struct gfx2_surf *s = gfx2_ext_surf(&l->x, m->data.sid);
    if (s->usage != GFX2_USE_BUFFER || s->pool != GFX2_POOL_SYSMEM ||
        m->count > s->bytes / sizeof(GFX2_MpegItem) ||
        m->words > (s->bytes - m->count * sizeof(GFX2_MpegItem)) / 4) return OS32_ERR_INVAL;
    return s->gen == m->data.gen ? 0 : OS32_ERR_STALE;
}

static int run_valid(const struct gfx2_ext *x, const GFX2_MpegRun *m)
{
    if (!m->count) return 0;
    // 係数の語は、装置が書く先を変えない。
    const GFX2_MpegItem *it = gfx2_mpeg_run_items(x, m);
    for (u32 i = 0; i < m->count; ++i, ++it) {
        if (it->mbx >= m->dst.w / 16 || it->mby >= m->dst.h / 16 || it->cbp > 63)
            return OS32_ERR_INVAL;
        for (unsigned k = 0; k < 2; ++k) {
            for (unsigned j = 0; j < 2; ++j) {
                const GFX2_MpegTap *t = &it->tap[k][j];
                if (t->ref > 2 || (t->ref && !m->src[t->ref - 1].fmt))
                    return OS32_ERR_INVAL;
            }
        }
    }
    return 0;
}

static int record(struct list_scan *l, GFX2_ExtHeader *p, u32 left)
{
    void *rec = p;
    const GFX2_Caps *caps = &l->a->caps;
    if (left < sizeof(*p) || p->bytes > left || (p->bytes & 3) || p->bytes < sizeof(*p))
        return OS32_ERR_INVAL;
    if (p->code == GFX2_EXT_3D_QUERY && p->bytes == sizeof(GFX2_3dQuery) &&
        ((GFX2_3dQuery *)rec)->op == 2) l->results = true;
    else l->commands = true;
    if (l->results && l->commands) return OS32_ERR_INVAL;

    switch (p->code) {
    case GFX2_EXT_MPEG_PICTURE:
        return gfx2_ext_list_picture(l, p);
    case GFX2_EXT_MPEG_BLOCK:
        return gfx2_ext_list_run(l, p);
    case GFX2_EXT_3D_DRAW: {
        GFX2_3dDraw *d = rec;
        if (p->bytes != sizeof(*d) || !d->prim || d->prim > 10 || !d->count ||
            d->count > caps->max_prim || d->restart > 1) return OS32_ERR_INVAL;
        if (!d->index_bits) return d->index_sid ? OS32_ERR_INVAL : 0;
        if (d->first || (d->index_bits != 16 && d->index_bits != 32)) return OS32_ERR_INVAL;
        u32 width = d->index_bits / 8;
        int rc = bind_surface(l, &d->index_sid, GFX2_CPU_R | GFX2_REF_CPU);
        if (rc) return rc;
        const struct gfx2_surf *s = gfx2_ext_surf(&l->x, d->index_sid);
        if (s->usage != GFX2_USE_BUFFER || s->pool == GFX2_POOL_VRAM ||
            d->index_off % width || d->index_off + (u64)d->count * width > s->bytes)
            return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_RASTER: {
        GFX2_3dRaster *r = rec;
        if (p->bytes != sizeof(*r) || r->flags > 0xffff || r->cull > 3 || r->fill_front > 2 ||
            r->fill_back > 2 || r->clip_planes > 63 || r->sample_off > 15 || r->sprite > 255)
            return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_VERTEX:
        if (p->bytes < sizeof(GFX2_3dVertex)) return OS32_ERR_INVAL;
        return vertex_record(l, rec);
    case GFX2_EXT_3D_TEXTURE: {
        GFX2_3dTexture *t = rec;
        if (p->bytes != sizeof(*t) || t->unit >= 16 || t->unit >= caps->max_tex_stages)
            return OS32_ERR_INVAL;
        if (!t->sid) return 0;
        if (t->wrap_s > 7 || t->wrap_t > 7 || t->wrap_r > 7 || t->min > 1 || t->mag > 1 ||
            t->mip > 2 || t->cmp > 7 || t->flags > 15 || t->env > 4 ||
            (t->aniso > 1 && t->aniso != 16 && ((t->aniso & 1) || t->aniso > 12)))
            return OS32_ERR_INVAL;
        int rc = bind_surface(l, &t->sid, GFX2_CPU_R);
        if (rc) return rc;
        const struct gfx2_surf *s = gfx2_ext_surf(&l->x, t->sid);
        if (!(s->usage & GFX2_USE_TEXTURE) || s->pool == GFX2_POOL_SYSMEM ||
            ((t->flags & GFX2_TX_COMPARE) && !depth_format(s->fmt))) return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_PROGRAM: {
        GFX2_3dProgram *g = rec;
        u32 base = __builtin_offsetof(GFX2_3dProgram, code);
        if (p->bytes < base || g->stage > 1 || g->lang > 2 ||
            p->bytes != base + (g->stage && g->lang ? 4ULL * g->words : 0)) return OS32_ERR_INVAL;
        if (g->lang == 2) {
            if (!g->stage || g->words || g->sid) return OS32_ERR_INVAL;
            return caps->vs_version == 2 ? 0 : OS32_ERR_NOSYS;
        }
        if (!g->lang) return g->sid ? OS32_ERR_INVAL : 0;
        if ((g->stage ? caps->vs_version : caps->ps_version) != 1) return OS32_ERR_NOSYS;
        if (!g->words || (g->words & 3) || g->words > (g->stage ? 2048u : 16384u))
            return OS32_ERR_INVAL;
        if (g->stage) return g->sid ? OS32_ERR_INVAL : 0;
        int rc = bind_buffer(l, &g->sid);
        if (rc) return rc;
        if ((g->offset & 63) || g->offset + 4ULL * g->words > gfx2_ext_surf(&l->x, g->sid)->bytes)
            return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_CONSTANT: {
        GFX2_3dConstant *c = rec;
        if (p->bytes < sizeof(*c) || !c->count || (u64)c->first + c->count > caps->max_vp_const ||
            p->bytes != __builtin_offsetof(GFX2_3dConstant, v) + 16ULL * c->count)
            return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_TARGET: {
        GFX2_3dTarget *t = rec;
        if (p->bytes < sizeof(*p) + sizeof(t->op)) return OS32_ERR_INVAL;
        if (t->op == 0 && p->bytes == sizeof(*t)) return target_record(l, t);
        if (t->op == 1 && p->bytes == sizeof(GFX2_3dCopy)) return copy_record(l, rec);
        return OS32_ERR_INVAL;
    }
    case GFX2_EXT_3D_CLEAR: {
        GFX2_3dClear *c = rec;
        if (p->bytes != sizeof(*c) || !c->mask || (c->mask & ~0xf3u)) return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_DEPTH_STENCIL: {
        GFX2_3dDepthStencil *d = rec;
        if (p->bytes != sizeof(*d) || d->flags > 31 || d->zfunc > 7 ||
            !stencil_valid(&d->front) || !stencil_valid(&d->back)) return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_BLEND: {
        GFX2_3dBlend *b = rec;
        if (p->bytes != sizeof(*b) || (b->flags & ~0xf0fu) || b->afunc > 7 || b->aref > 255 ||
            b->src_rgb > 14 || b->dst_rgb > 14 || b->src_a > 14 || b->dst_a > 14 ||
            b->eq_rgb > 4 || b->eq_a > 4 || b->logic > 15 || b->mask_off > 0xffff)
            return OS32_ERR_INVAL;
        break;
    }
    case GFX2_EXT_3D_QUERY:
        if (p->bytes != sizeof(GFX2_3dQuery)) return OS32_ERR_INVAL;
        return query_record(l, rec);
    default: return OS32_ERR_INVAL;
    }
    return 0;
}

static u32 index_max16(const struct gfx2_ext_ref *r, u32 off, u32 count)
{
    u32 max = 0;
    while (count) {
        u32 bytes = count * 2;
        const u8 *p = gfx2_ext_run(r, off, &bytes);
        count -= bytes / 2;
        off += bytes;
        if (bytes & 2) {
            u32 idx = le16_rd(p);
            if (idx > max) max = idx;
            p += 2;
            bytes -= 2;
        }
        for (; bytes; bytes -= 4, p += 4) {
            u32 pair = le32_rd(p);
            if ((pair & 65535) > max) max = pair & 65535;
            if ((pair >> 16) > max) max = pair >> 16;
        }
    }
    return max;
}

static int draw_valid(const struct gfx2_ext *x, const struct gfx2_3d_state *st,
                      const GFX2_3dDraw *d)
{
    const GFX2_3dTarget *t = st->target;
    const GFX2_3dVertex *v = st->vertex;
    if (!t || !v) return OS32_ERR_INVAL;
    if ((!st->program[1] || !st->program[1]->lang) &&
        (!fixed_vertex(v) || (st->tex[1] && v->n != 5))) return OS32_ERR_INVAL;
    if ((!st->program[0] || !st->program[0]->lang) && st->tex[1] && !st->tex[0])
        return OS32_ERR_INVAL;
    for (u32 i = 0; i < 16; i++) {
        if (!st->tex[i]) continue;
        u32 sid = st->tex[i]->sid;
        if (sid == t->depth.sid) return OS32_ERR_INVAL;
        for (u32 j = 0; j < t->ncolor; j++)
            if (sid == t->color[j].sid) return OS32_ERR_INVAL;
    }
    u64 max = 0;
    if (!d->index_bits) max = (u64)d->first + d->count - 1;
    else if (d->index_bits == 16 && !d->restart)
        max = index_max16(&x->ref[d->index_sid - 1], d->index_off, d->count);
    else {
        const struct gfx2_ext_ref *r = &x->ref[d->index_sid - 1];
        for (u32 i = 0; i < d->count; i++) {
            u32 idx = gfx2_ext_index(r, d->index_off + i * (d->index_bits / 8), d->index_bits);
            if (d->restart && idx == d->restart_index) continue;
            if (idx > max) max = idx;
        }
    }
    static const u8 widths[] = {1, 2, 4, 2, 1, 2, 0, 1};
    for (u32 i = 0; i < v->n; i++) {
        const GFX2_3dAttr *a = &v->a[i];
        if (!a->sid) {
            if ((max + 1) * a->stride > 4ULL * v->inline_words) return OS32_ERR_INVAL;
        } else if (a->offset + max * a->stride + widths[a->type] * a->count >
                   gfx2_ext_surf(x, a->sid)->bytes) return OS32_ERR_INVAL;
    }
    return 0;
}

static int clear_valid(const struct gfx2_ext *x, const GFX2_3dTarget *t, const GFX2_3dClear *c)
{
    if (!t || ((c->mask & 3) && !t->depth.sid) || ((c->mask & 2) &&
        gfx2_ext_surf(x, t->depth.sid)->fmt != GFX2_FMT_Z24S8)) return OS32_ERR_INVAL;
    if (c->mask & 0xf0) {
        if (!t->ncolor) return OS32_ERR_INVAL;
        u32 fmt = gfx2_ext_surf(x, t->color[0].sid)->fmt;
        if (fmt == GFX2_FMT_RGBA16F || fmt == GFX2_FMT_RGBA32F || fmt == GFX2_FMT_R32F)
            return OS32_ERR_NOSYS;
    }
    return 0;
}

static int scan_list(struct list_scan *l)
{
    struct gfx2_ext *x = &l->x;
    const GFX2_ExtHeader *p = NULL;
    int rc;
    while ((p = gfx2_ext_next(x, p))) {
        rc = record(l, (GFX2_ExtHeader *)p, x->bytes - ((const u8 *)p - (const u8 *)x->rec));
        if (rc) return rc;
    }
    if (l->open) return OS32_ERR_INVAL;
    for (u32 i = 0; i < x->nref; i++) {
        struct gfx2_ext_ref *r = &l->refs[i];
        if (!(r->access & GFX2_REF_CPU)) continue;
        if (r->access & GFX2_CPU_W) return OS32_ERR_INVAL;
        rc = gfx2_cpu_begin(r->s, GFX2_CPU_R, 1000000);
        if (rc) return rc;
        if (r->s->pool == GFX2_POOL_SYSMEM) r->kva = r->s->kva;
        else {
            u32 n;
            rc = gfx2_gart_pfns(r->s, &r->pfn, &n);
            if (rc) return rc;
        }
    }
    struct gfx2_3d_state st = {0};
    while ((p = gfx2_ext_next(x, p))) {
        gfx2_3d_apply(&st, p);
        if (p->code == GFX2_EXT_3D_DRAW) rc = draw_valid(x, &st, (const void *)p);
        else if (p->code == GFX2_EXT_3D_CLEAR) rc = clear_valid(x, st.target, (const void *)p);
        else if (p->code == GFX2_EXT_MPEG_BLOCK)
            rc = run_valid(x, (const void *)p);
        else continue;
        if (rc) return rc;
    }
    return 0;
}

static int list_pages(u32 bytes)
{
    return (bytes + GFX2_LIST_SURFACES * sizeof(struct gfx2_ext_ref) + PAGE_SIZE - 1) / PAGE_SIZE;
}

static void list_free(const struct gfx2_ext *x)
{
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(x->rec) >> 12, list_pages(x->bytes));
}

static bool list_header(const struct gfx2_ext_caller *caller, const GFX2_ExtHeader *cmd,
                        GFX2_ExtList *h)
{
    return copy_caller_bytes(&caller->access, cmd, h, sizeof(*h)) && h->check <= 1 &&
           h->h.code == GFX2_EXT_LIST && h->h.bytes >= sizeof(*h) &&
           h->h.bytes <= GFX2_LIST_MAX && !(h->h.bytes & 3);
}

static int prepare_list(struct list_scan *l, const GFX2_ExtHeader *cmd, GFX2_ExtList h)
{
    struct gfx2_adapter *a = l->a;
    if (!arch_cpu_3d_ok() || !a->caps.tier3d_now) return OS32_ERR_NOSYS;
    u32 pfn, bytes = h.h.bytes;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, list_pages(bytes), MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), 0, &pfn)) return OS32_ERR_NOSPC;
    GFX2_ExtList *copy = P2V(pfn << 12);
    struct gfx2_ext_ref *refs = (void *)((u8 *)copy + bytes);
    l->refs = refs;
    l->x = (struct gfx2_ext){&copy->h, bytes, refs, 0};
    int rc = OS32_ERR_INVAL;
    if (copy_caller_bytes(&l->caller->access, cmd, copy, bytes) && copy->h.code == h.h.code &&
        copy->h.bytes == bytes && copy->check == h.check) rc = scan_list(l);
    if (rc) list_free(&l->x);
    return rc;
}


static int read_results(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                        const struct gfx2_exec *ex, bool wait)
{
    const struct gfx2_ext *x = ex->ext;
    u8 *buf = (u8 *)x->ref;
    int rc = wait ? gfx2_fence_wait_k(a, a->fence.issued, 1000000) : 0;
    if (!rc) rc = a->be->readback(a->ctx, ex, buf);
    if (rc) return rc;
    const GFX2_ExtHeader *p = NULL;
    while ((p = gfx2_ext_next(x, p))) {
        const GFX2_3dQuery *q = (const void *)p;
        if (!copy_to_caller(&caller->access, (void *)(uptr)q->out, buf, sizeof(GFX2_3dResult)))
            return OS32_ERR_INVAL;
        buf += sizeof(GFX2_3dResult);
    }
    return 0;
}

static int execute_list(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                        const struct gfx2_exec *ex)
{
    const struct gfx2_ext *x = ex->ext;
    const GFX2_ExtHeader *p = NULL;
    bool results = false, wait = false;
    u32 taken = 0;
    while ((p = gfx2_ext_next(x, p))) {
        if (p->code != GFX2_EXT_3D_QUERY) continue;
        const GFX2_3dQuery *q = (const void *)p;
        if (q->op == 2) {
            results = true;
            wait |= q->wait;
        } else if (q->op == 0 || q->op == 3) taken |= 1u << q->id;
    }
    if (results) return read_results(caller, a, ex, wait);

    u32 f = gfx2_fence_reserve(a);
    if (!f) return OS32_ERR_STALE;
    if (a->be->emit(a->ctx, ex, f)) {
        gfx2_fence_commit_fail_refs(a, f, x->ref, x->nref, OS32_ERR_IO);
        return OS32_ERR_IO;
    }
    for (u32 id = 0; taken; id++, taken >>= 1)
        if ((taken & 1) && !a->query_owner[id]) a->query_owner[id] = caller->access.owner;
    if (gfx2_fence_commit_refs(a, f, x->ref, x->nref)) return OS32_ERR_IO;
    int rc = a->be->kick(a->ctx);
    if (rc) gfx2_fence_commit_fail(a, f, NULL, NULL, rc);
    return rc ? OS32_ERR_IO : 0;
}

int gfx2_ext_list(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                  const GFX2_ExtHeader *cmd)
{
    GFX2_ExtList h;
    struct list_scan l = {.caller = caller, .a = a};
    if (!list_header(caller, cmd, &h)) return OS32_ERR_INVAL;
    int rc = prepare_list(&l, cmd, h);
    if (!rc) {
        struct gfx2_exec ex = {.ext = &l.x};
        rc = a->be->check(a->ctx, &ex);
        if (!rc && !h.check) {
            rc = execute_list(caller, a, &ex);
            if (!rc && l.draw) {
                const GFX2_3dCopy *c = l.copy;
                gfx2_dirty_mark(l.draw, &(struct gfx2_rect){c->dx, c->dy, c->dw, c->dh});
            }
        }
        list_free(&l.x);
    }
    if (h.check && rc == OS32_ERR_NOSYS) return GFX2_HOW_NOSUPPORT;
    return h.check && !rc ? GFX2_HOW_HW : rc;
}
