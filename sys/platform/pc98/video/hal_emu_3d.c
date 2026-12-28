/* HAL_EMU_DESIGN §5。中核が束の形と面・頂点の範囲を検査済み。 */
#include "hal_emu.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

void he_3d_caps(GFX2_Caps *out)
{
    out->vs_version = 2;
    out->max_vp_const = 34;
}

struct scene {
    struct he_cmd cmd;
    struct he_scene2 *list;
    const GFX2_3dConstant *constant;
    bool state_dirty, tex_dirty, tl_dirty;
};

static void flush(struct scene *s)
{
    if (!s->list || s->list->bytes == sizeof(*s->list)) return;
    /* ホストの画面切替中の失敗で装置を LOST にしない。 */
    (void)he_send(s->cmd);
    s->list->bytes = sizeof(*s->list);
    s->state_dirty = s->tex_dirty = s->tl_dirty = true;
}

static void *append(struct scene *s, u32 bytes)
{
    void *p = (u8 *)s->list + s->list->bytes;
    s->list->bytes += bytes;
    return p;
}

static int target(struct scene *s, const struct gfx2_ext *x, const GFX2_3dTarget *t)
{
    if (t->ncolor != 1 || t->color[0].level) return OS32_ERR_NOSYS;
    const struct gfx2_surf *c = gfx2_ext_surf(x, t->color[0].sid);
    const struct gfx2_surf *z = gfx2_ext_surf(x, t->depth.sid);
    if (c->fmt != GFX2_FMT_RGB565 && c->fmt != GFX2_FMT_XRGB8888 &&
        c->fmt != GFX2_FMT_ARGB8888) return OS32_ERR_NOSYS;
    u32 w, h;
    gfx2_3d_ref_size(x, t->color, &w, &h);
    if (z && (t->depth.level || z->w != w || z->h != h)) return OS32_ERR_NOSYS;
    s->cmd = (struct he_cmd){.op = HE_SCENE2, .flags = HE_KEEP_COLOR, .fmt = c->fmt,
        .dst = he_surf_pa(c), .dp = c->pitch, .w = w, .h = h,
        .src = he_work_pa(), .arg = z ? z->priv[0] : 0};
    return 0;
}

static struct he_level level(const struct gfx2_surf *s, u32 i)
{
    if (!i) return (struct he_level){he_surf_pa(s), s->pitch};
    /* 作成時と同じ layout から段の位置を引く。 */
    struct gfx2_surf_layout l;
    hal_emu_v2.layout(NULL, s, &l);
    return (struct he_level){he_surf_pa(s) + l.level[i].off, l.level[i].pitch};
}

static int copy(const struct gfx2_ext *x, const GFX2_3dCopy *c, bool emit)
{
    const struct gfx2_surf *src = gfx2_ext_surf(x, c->src.sid);
    const struct gfx2_surf *dst = gfx2_ext_surf(x, c->dst.sid);
    if (c->sw != c->dw || c->sh != c->dh || src->fmt != dst->fmt ||
        src->fmt < GFX2_FMT_INDEX8 || src->fmt > GFX2_FMT_ARGB8888) return OS32_ERR_NOSYS;
    if (!emit) return 0;
    struct he_level a = level(src, c->src.level), b = level(dst, c->dst.level);
    u32 cpp = gfx2_fmt_bytes(src->fmt);
    return he_send((struct he_cmd){.op = HE_COPY, .fmt = src->fmt, .w = c->sw, .h = c->sh,
        .src = a.addr + c->sy * a.pitch + c->sx * cpp, .sp = a.pitch,
        .dst = b.addr + c->dy * b.pitch + c->dx * cpp, .dp = b.pitch});
}

static bool supported(const struct gfx2_ext *x, const GFX2_ExtHeader *p)
{
    const void *rec = p;
    switch (p->code) {
    case GFX2_EXT_3D_RASTER: {
        const GFX2_3dRaster *r = rec;
        return !(r->flags & ~(GFX2_RS_FRONT_CCW | GFX2_RS_SCISSOR | GFX2_RS_SPECULAR)) &&
            r->cull != 3 && r->fill_front < 2 && r->fill_back < 2 &&
            (r->cull || r->fill_front == r->fill_back) && !r->clip_planes && !r->sample_off &&
            !r->sprite && (!r->point_size || r->point_size == 0x3f800000) &&
            (!r->line_width || r->line_width == 8);
    }
    case GFX2_EXT_3D_VERTEX: {
        const GFX2_3dVertex *v = rec;
        if (v->n != 4) return false;
        const GFX2_3dAttr *a = v->a;
        if (a->stride == 32) return true; /* lang 0 は中核が全属性を照合 */
        static const u8 slot[] = {0, 2, 3, 8}, offset[] = {0, 12, 24, 28};
        for (u32 i = 0; i < 4; ++i)
            if (a[i].stride != 44 || a[i].sid != a->sid || a[i].slot != slot[i] ||
                a[i].offset != a->offset + offset[i] || a[i].count != (i < 2 ? 3u : i == 2 ? 4u : 2u) ||
                a[i].type != (i == 2 ? GFX2_ATTR_BGRA8 : GFX2_ATTR_F32)) return false;
        return true;
    }
    case GFX2_EXT_3D_TEXTURE: {
        const GFX2_3dTexture *t = rec;
        if (t->unit) return false;
        if (!t->sid) return true;
        const struct gfx2_surf *img = gfx2_ext_surf(x, t->sid);
        struct gfx2_surf_layout layout;
        /* 単段の面は中核の線形配置でも作れる。装置の形式をここで確かめる。 */
        return t->wrap_s <= 2 && t->wrap_t <= 2 && t->wrap_r <= 2 && t->aniso <= 1 &&
            !t->flags && !t->env && !t->lod_bias && !t->lod_min && !t->lod_max &&
            !hal_emu_v2.layout(NULL, img, &layout);
    }
    case GFX2_EXT_3D_DEPTH_STENCIL:
        return !(((const GFX2_3dDepthStencil *)rec)->flags & ~7u);
    case GFX2_EXT_3D_BLEND: {
        const GFX2_3dBlend *b = rec;
        u32 a = b->src_rgb, d = b->dst_rgb;
        if (b->flags & 12) return false;
        /* RGB の混合に使える定数は 1 組。 */
        return !((a >= 13 && (d == 11 || d == 12)) || (d >= 13 && (a == 11 || a == 12)));
    }
    case GFX2_EXT_3D_PROGRAM: {
        const GFX2_3dProgram *g = rec;
        return !g->lang || g->lang == 2;
    }
    case GFX2_EXT_3D_CONSTANT: {
        const GFX2_3dConstant *c = rec;
        return !c->first && c->count >= 10 && c->count <= 34 && !((c->count - 10) % 3);
    }
    default:
        return false;
    }
}

static void state(struct scene *s, const struct gfx2_3d_state *st)
{
    struct he_state *a = append(s, sizeof(*a));
    *a = (struct he_state){.h = {HE_STATE, sizeof(*a)}};
    const GFX2_3dRaster *r = st->raster;
    if (r) {
        bool ccw = r->flags & GFX2_RS_FRONT_CCW;
        if (r->cull) a->flags |= (ccw == (r->cull == 2)) ? HE_CULL_CW : HE_CULL_CCW;
        if (r->cull == 1 ? r->fill_back : r->fill_front) a->flags |= HE_WIRE;
        if (r->flags & GFX2_RS_SPECULAR) a->flags |= HE_SPECULAR;
    }
    const GFX2_3dDepthStencil *z = st->depth;
    if (z && s->cmd.arg) {
        if (z->flags & 1) a->flags |= HE_ZTEST;
        if (z->flags & 2) a->flags |= HE_ZWRITE;
        if (z->flags & 4) a->flags |= HE_STENCIL;
        a->zfunc = z->zfunc;
        a->func = z->front.func;
        a->ref = z->front.ref;
        a->mask = z->front.mask;
        a->wmask = z->front.wmask;
        a->fail = z->front.fail;
        a->zfail = z->front.zfail;
        a->zpass = z->front.zpass;
    }
    const GFX2_3dBlend *b = st->blend;
    if (b) {
        if (b->flags & GFX2_BL_ALPHA_TEST) a->flags |= HE_ALPHA_TEST;
        if ((b->flags & 2) && !(b->flags & 0x100)) a->flags |= HE_BLEND;
        a->afunc = b->afunc;
        a->aref = b->aref;
        a->src_rgb = b->src_rgb;
        a->dst_rgb = b->dst_rgb;
        a->src_a = b->src_a;
        a->dst_a = b->dst_a;
        a->eq_rgb = b->eq_rgb;
        a->eq_a = b->eq_a;
        a->color = b->color;
        a->mask_off = b->mask_off & 15;
    }
}

static void texture(struct scene *s, const struct gfx2_ext *x, const GFX2_3dTexture *t)
{
    const struct gfx2_surf *img = t ? gfx2_ext_surf(x, t->sid) : NULL;
    u32 n = img ? img->levels : 0;
    u32 bytes = sizeof(struct he_texture) + n * sizeof(struct he_level);
    struct he_texture *a = append(s, bytes);
    *a = (struct he_texture){.h = {HE_TEXTURE, bytes}};
    if (!img) return;
    a->fmt = img->fmt;
    a->width = img->w;
    a->height = img->h;
    a->levels = n;
    a->wrap_s = t->wrap_s;
    a->wrap_t = t->wrap_t;
    a->min_filter = t->min;
    a->mag_filter = t->mag;
    a->mip = t->mip;
    a->level[0] = (struct he_level){he_surf_pa(img), img->pitch};
    if (n == 1) return;
    struct gfx2_surf_layout layout;
    hal_emu_v2.layout(NULL, img, &layout);
    for (u32 i = 1; i < n; ++i) {
        const GFX2_SurfaceLevel *l = &layout.level[i];
        a->level[i] = (struct he_level){he_surf_pa(img) + l->off, l->pitch};
    }
}

static void transform(struct scene *s, const GFX2_3dRaster *r)
{
    const GFX2_3dConstant *c = s->constant;
    u32 bytes = sizeof(struct he_transform) + 16 * c->count;
    struct he_transform *t = append(s, bytes);
    const u32 *values = c->v;
    *t = (struct he_transform){.h = {HE_TRANSFORM, bytes}, .vw = s->cmd.w, .vh = s->cmd.h,
        .nlight = (c->count - 10) / 3, .power = values[9 * 4 + 3]};
    if (r && r->vw) {
        t->vx = r->vx;
        t->vy = r->vy;
        t->vw = r->vw;
        t->vh = r->vh;
    }
    kmemcpy(t + 1, values, 16 * c->count);
    s->tl_dirty = false;
}

static int paint(struct scene *s, const struct gfx2_ext *x, const struct gfx2_3d_state *st,
                 const GFX2_ExtHeader *p)
{
    const void *rec = p;
    bool clear = p->code == GFX2_EXT_3D_CLEAR;
    const GFX2_3dDraw *d = rec;
    u32 count = 0;
    bool tl = st->program[1] && st->program[1]->lang == 2;
    if (!clear) {
        if (tl && (!s->constant || st->vertex->a[0].stride != 44)) return OS32_ERR_NOSYS;
        if (d->prim == 3 || d->prim > 7 || d->index_bits || d->restart)
            return OS32_ERR_NOSYS;
        if (st->depth && (st->depth->flags & 4)) {
            const struct gfx2_surf *z = gfx2_ext_surf(x, st->target->depth.sid);
            if (!z || z->fmt != GFX2_FMT_Z24S8) return OS32_ERR_NOSYS;
        }
        count = d->count;
        if (d->prim == GFX2_PRIM_LINES) count -= count % 2;
        if (d->prim == GFX2_PRIM_TRIANGLES) count -= count % 3;
        if (count < (d->prim == 1 ? 1u : d->prim <= 4 ? 2u : 3u)) return 0;
    }
    struct gfx2_rect r;
    if (!s->list || !gfx2_3d_rect(x, st, clear, &r)) return 0;
    struct he_rect clip = {r.x, r.y, r.x + r.w, r.y + r.h};
    u32 need = clear ? sizeof(struct he_clear) : sizeof(struct he_state) +
        sizeof(struct he_texture) + HE_LEVEL_MAX * sizeof(struct he_level) +
        sizeof(struct he_transform) + 34 * 16 + sizeof(struct he_draw_tl);
    if (s->list->bytes + need > HE_WORK) flush(s);
    if (clear) {
        const GFX2_3dClear *c = rec;
        u32 mask = c->mask;
        if (s->cmd.fmt != GFX2_FMT_ARGB8888 && (mask & 0x70) == 0x70) mask |= 0x80;
        struct he_clear *a = append(s, sizeof(*a));
        *a = (struct he_clear){{HE_CLEAR, sizeof(*a)}, mask, c->color, c->depth, c->stencil, clip};
    } else {
        if (s->state_dirty) state(s, st);
        if (s->tex_dirty) texture(s, x, st->tex[0]);
        if (tl && s->tl_dirty) transform(s, st->raster);
        s->state_dirty = s->tex_dirty = false;
        const GFX2_3dAttr *v = st->vertex->a;
        u32 base = v->sid ? he_surf_pa(gfx2_ext_surf(x, v->sid)) + v->offset :
                            V2P(v + st->vertex->n);
        u32 bytes = tl ? sizeof(struct he_draw_tl) : sizeof(struct he_draw2);
        struct he_draw2 *a = append(s, bytes);
        *a = (struct he_draw2){.h = {tl ? HE_DRAW_TL : HE_DRAW, bytes}, .prim = d->prim,
            .vertices = base + d->first * v->stride, .count = count, .clip = clip};
        if (tl) ((struct he_draw_tl *)a)->stride = v->stride;
    }
    return 0;
}

static int walk(const struct gfx2_ext *x, bool emit)
{
    struct gfx2_3d_state st = {0};
    struct scene s = {.state_dirty = true, .tex_dirty = true};
    if (emit) {
        s.list = P2V(he_work_pa());
        *s.list = (struct he_scene2){2, sizeof(*s.list)};
    }
    const GFX2_ExtHeader *p = NULL;
    while ((p = gfx2_ext_next(x, p))) {
        const void *rec = p;
        if (p->code == GFX2_EXT_3D_TARGET) {
            const GFX2_3dTarget *t = rec;
            flush(&s);
            int rc = t->op ? copy(x, rec, emit) : target(&s, x, t);
            if (rc) return rc;
            if (t->op) continue;
        } else if (p->code == GFX2_EXT_3D_DRAW || p->code == GFX2_EXT_3D_CLEAR) {
            int rc = paint(&s, x, &st, p);
            if (rc) return rc;
            continue;
        } else if (!supported(x, p)) return OS32_ERR_NOSYS;
        gfx2_3d_apply(&st, p);
        if (p->code == GFX2_EXT_3D_CONSTANT) s.constant = rec;
        if (p->code == GFX2_EXT_3D_TARGET || p->code == GFX2_EXT_3D_RASTER ||
            p->code == GFX2_EXT_3D_PROGRAM || p->code == GFX2_EXT_3D_CONSTANT) s.tl_dirty = true;
        if (p->code == GFX2_EXT_3D_TEXTURE) s.tex_dirty = true;
        else if (p->code != GFX2_EXT_3D_VERTEX && p->code != GFX2_EXT_3D_CONSTANT) s.state_dirty = true;
    }
    flush(&s);
    return 0;
}

int he_3d_check(const struct gfx2_exec *ex)
{
    return walk(ex->ext, false);
}

int he_3d_emit(const struct gfx2_exec *ex)
{
    return walk(ex->ext, true);
}
