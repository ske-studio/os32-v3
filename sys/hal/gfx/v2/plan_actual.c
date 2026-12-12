/* Plan one validated 80-byte operation before batch execution. */
#include "gfx2_sw.h"
#include "kstring.h"
#include "sys/kern/exec/exec.h"
#include "kmalloc.h"
#include "display_provider.h"
#include "os32_gfx2_ext2d.h"

int gfx2_range(u32 data, u32 pitch, u32 row, u32 h, int user, int write)
{
    u32 bytes;
    if (!data || !h || !row || pitch < row || (h - 1) > (~0UL - row) / pitch)
        return 0;
    bytes = (h - 1) * pitch + row;
    if (bytes - 1 > ~0UL - data) return 0;
    return !user || (write ? ring3_user_range_writable(data, bytes) :
                            ring3_user_range_ok(data, bytes));
}

/* Zero every permitted field; anything remaining is an unused input. */
static int fields(const GFX2_Op *o)
{
    GFX2_Op z = *o;
    u32 flags = 0;
    z.op = 0;
    switch (o->op) {
    case GFX2_OP_FILL:
        flags = GFX2_F_PAT | GFX2_F_CLIP;
        z.dst = 0; z.dx = z.dy = z.dw = z.dh = 0; z.fg.v = 0; z.rop = 0;
        break;
    case GFX2_OP_COPY: case GFX2_OP_STRETCH: case GFX2_OP_ROP4: case GFX2_OP_ALPHA:
        flags = GFX2_F_CLIP;
        z.dst = z.src = 0; z.dx = z.dy = z.dw = z.dh = 0;
        z.sx = z.sy = z.sw = z.sh = 0;
        if (o->op == GFX2_OP_ALPHA) {
            flags |= GFX2_F_ALPHA_PIXEL;
            z.fg.x = 0;
        } else {
            z.rop = 0; z.fg.v = 0; flags |= GFX2_F_PAT;
            if (o->op != GFX2_OP_ROP4) flags |= GFX2_F_SRCKEY | GFX2_F_DSTKEY;
            else z.data = z.pitch = 0;
            if (o->op == GFX2_OP_STRETCH) flags |= GFX2_F_FILTER;
        }
        break;
    case GFX2_OP_MONO:
        flags = GFX2_F_CLIP;
        z.dst = 0; z.dx = z.dy = z.dw = z.dh = 0;
        z.fg.v = z.bg.v = 0; z.bg.x = 0; z.data = z.pitch = 0;
        break;
    case GFX2_OP_HOSTDATA:
        flags = GFX2_F_SRCKEY | GFX2_F_CLIP;
        z.dst = 0; z.dx = z.dy = z.dw = z.dh = 0; z.data = z.pitch = 0;
        break;
    case GFX2_OP_READBACK:
        z.src = 0; z.sx = z.sy = z.sw = z.sh = 0; z.data = z.pitch = 0;
        break;
    case GFX2_OP_LINE:
        flags = GFX2_F_CLIP;
        z.dst = 0; z.dx = z.dy = z.sx = z.sy = 0; z.fg.v = 0; z.rop = 0;
        break;
    case GFX2_OP_SET_PATTERN:
        flags = GFX2_F_PAT_COLOR;
        z.data = 0; z.fg.v = z.bg.v = z.bg.x = 0;
        break;
    default: return OS32_ERR_INVAL;
    }
    if (o->flags & ~flags) return OS32_ERR_INVAL;
    if (o->flags & GFX2_F_CLIP) z.cx = z.cy = z.cw = z.ch = 0;
    if (o->flags & GFX2_F_SRCKEY) z.skey.v = z.skey.x = 0;
    if (o->flags & GFX2_F_DSTKEY) z.dkey.v = z.dkey.x = 0;
    z.flags = 0;
    for (u32 i = 0; i < sizeof(z); i++)
        if (((const u8 *)&z)[i]) return OS32_ERR_INVAL;
    if ((o->op == GFX2_OP_MONO || o->op == GFX2_OP_SET_PATTERN) &&
        (o->bg.x & ~GFX2_CX_TRANSPARENT)) return OS32_ERR_INVAL;
    if (o->op == GFX2_OP_ALPHA && o->fg.x > 255) return OS32_ERR_INVAL;
    if (o->op == GFX2_OP_COPY || o->op == GFX2_OP_ROP4) {
        if (o->sw != o->dw || o->sh != o->dh) return OS32_ERR_INVAL;
    }
    if (o->op == GFX2_OP_FILL || o->op == GFX2_OP_LINE) {
        if (o->rop > 255 || (((o->rop >> 2) ^ o->rop) & 0x33)) return OS32_ERR_INVAL;
    }
    if (o->op == GFX2_OP_COPY && (o->rop > 255 ||
        ((o->flags & (GFX2_F_SRCKEY | GFX2_F_DSTKEY)) && o->rop != GFX2_ROP_SRCCOPY)))
        return OS32_ERR_INVAL;
    if (o->op == GFX2_OP_STRETCH && o->rop != GFX2_ROP_SRCCOPY) return OS32_ERR_INVAL;
    if ((o->flags & GFX2_F_SRCKEY) && o->skey.v > o->skey.x) return OS32_ERR_INVAL;
    if ((o->flags & GFX2_F_DSTKEY) && o->dkey.v > o->dkey.x) return OS32_ERR_INVAL;
    return 0;
}

static struct gfx2_rect intersect(struct gfx2_rect r, struct gfx2_rect b)
{
    i32 right = r.x + r.w, bottom = r.y + r.h;
    if (right > b.x + b.w) right = b.x + b.w;
    if (bottom > b.y + b.h) bottom = b.y + b.h;
    if (r.x < b.x) r.x = b.x;
    if (r.y < b.y) r.y = b.y;
    r.w = right > r.x ? right - r.x : 0;
    r.h = bottom > r.y ? bottom - r.y : 0;
    return r;
}

int gfx2_plan_surface(struct gfx2_adapter *a, u32 sid, u32 owner, int write,
                   struct gfx2_surf **out, struct gfx2_view *v)
{
    int rc;
    GfxSyncCtx *ctx;
    u32 mode;
    struct gfx2_surf *s = gfx2_surf_get(sid, owner, &rc);
    if (!s) return rc == OS32_ERR_INVAL ? OS32_ERR_BUSY : rc;
    if (s->adapter != a->index) return OS32_ERR_INVAL;
    if (s->state == GFX2_ST_LOCKED_RW || (write && s->state == GFX2_ST_LOCKED_RO))
        return OS32_ERR_BUSY;
    if (s->state != GFX2_ST_IDLE && s->state != GFX2_ST_LOCKED_RO) return OS32_ERR_STALE;
    *out = s;
    v->base = s->kva ? s->kva : (u8 *)(uptr)s->map_va;
    v->pitch = s->pitch; v->w = s->w; v->h = s->h; v->fmt = s->fmt;
    if (s->role == GFX2_ROLE_DRAW) {
        struct gfx2_binding *binding;
        return gfx2_binding_get(a, s->head, &binding);
    }
    if ((s->flags & GFX2_SF_ALIAS) && !gfx2_sync_get(a, s->head, &ctx, &mode) &&
        mode == GFXSYNC_DIRECT) v->sync = ctx;
    return 0;
}

/* Compare row intervals in a common address space. */
static int rows_overlap(unsigned long long src, u32 sb, u32 sp, i32 sh,
                        unsigned long long dst, u32 db, u32 dp, i32 dh)
{
    for (i32 sy = 0, dy = 0; sy < sh && dy < dh;) {
        if (src + sb <= dst) { ++sy; src += sp; }
        else if (dst + db <= src) { ++dy; dst += dp; }
        else return 1;
    }
    return 0;
}

static void plan_mask_overlap(struct gfx2_exec *e, u32 cpp)
{
    const GFX2_Op *o = e->op;
    const struct gfx2_rect *c = &e->clip;
    u32 first = (c->x - o->dx) / 8, last = (c->x - o->dx + c->w - 1) / 8;
    unsigned long long mask = o->data + (unsigned long long)(c->y - o->dy) * o->pitch + first;
    unsigned long long offset = (unsigned long long)c->y * e->dv.pitch + c->x * cpp;
    u32 width = c->w * cpp;

    if (rows_overlap(mask, last - first + 1, o->pitch, c->h,
                     (uptr)e->dv.base + offset, width, e->dv.pitch, c->h) ||
        (e->dst->map_va && e->dst->map_va != (uptr)e->dv.base &&
         rows_overlap(mask, last - first + 1, o->pitch, c->h,
                      e->dst->map_va + offset, width, e->dv.pitch, c->h)))
        e->plan.save_bytes[1] = ((o->dw + 7u) / 8u) * o->dh;
}

int gfx2_plan_overlap(struct gfx2_exec *e)
{
    const GFX2_Op *o = e->op;
    const struct gfx2_surf *s = e->src, *d = e->dst;
    struct gfx2_fmt_info sf, df;
    if (!s || !d || !e->clip.w || !e->clip.h) return 0;
    if (gfx2_fmt_info(s->fmt, &sf) || gfx2_fmt_info(d->fmt, &df)) return OS32_ERR_INVAL;
    if (o->op == GFX2_OP_ROP4) plan_mask_overlap(e, df.cpp);
    if ((s->pool == GFX2_POOL_VRAM) != (d->pool == GFX2_POOL_VRAM)) return 0;
    if ((s->pool == GFX2_POOL_GART || d->pool == GFX2_POOL_GART) && s != d) return 0;

    int scaled = o->op == GFX2_OP_STRETCH || o->op == GFX2_OP_ALPHA;
    struct gfx2_rect source = scaled ? (struct gfx2_rect){o->sx, o->sy, o->sw, o->sh} :
        (struct gfx2_rect){o->sx + e->clip.x - o->dx, o->sy + e->clip.y - o->dy,
                           e->clip.w, e->clip.h};
    unsigned long long src = s->pool == GFX2_POOL_VRAM ? s->gpu_off : (uptr)e->sv.base;
    unsigned long long dst = d->pool == GFX2_POOL_VRAM ? d->gpu_off : (uptr)e->dv.base;
    src += (unsigned long long)source.y * s->pitch + source.x * sf.cpp;
    dst += (unsigned long long)e->clip.y * d->pitch + e->clip.x * df.cpp;
    u32 sb = source.w * sf.cpp, db = e->clip.w * df.cpp;
    if (rows_overlap(src, sb, s->pitch, source.h, dst, db, d->pitch, e->clip.h)) {
        if (!scaled && s->fmt == d->fmt && s->pitch == d->pitch)
            e->plan.descending = dst > src;
        else {
            unsigned long long size = (unsigned long long)o->sw * sf.cpp * o->sh;
            if (size > 0xffffffffu) return OS32_ERR_NOSPC;
            e->plan.save_bytes[0] = (u32)size;
        }
    }
    return 0;
}

u32 gfx2_surface_format(const struct gfx2_adapter *a, const struct gfx2_surf *s)
{
    if (s->role != GFX2_ROLE_DRAW) return s->fmt;
    const struct gfx2_binding *b = &a->head[s->head].binding;
    return b->screen.display_fmt ? b->screen.transfer_fmt : GFX2_FMT_PLANAR4;
}

u32 gfx2_surface_mask(const struct gfx2_adapter *a, const struct gfx2_surf *s)
{
    struct gfx2_fmt_info fmt;
    u32 format = gfx2_surface_format(a, s);
    if (!format) return 15;
    return gfx2_fmt_info(format, &fmt) ? 0 : ~0u >> (32 - 8 * fmt.cpp);
}

int gfx2_prepare_actual(struct gfx2_adapter *a, const GFX2_Op *o,
                     const struct gfx2_caller *caller, int user,
                     const struct gfx2_pattern *active_pat, struct gfx2_exec *e)
{
    int rc = fields(o);
    struct gfx2_fmt_info fmt;
    u32 row = 0, h = o->dh;
    if (rc) return rc;
    kmemset(e, 0, sizeof(*e)); e->op = o; e->caller = caller;
    if ((o->flags & GFX2_F_PAT) && !active_pat->kind) return OS32_ERR_INVAL;
    if (o->flags & GFX2_F_PAT) e->pat = active_pat;
    if (o->op == GFX2_OP_SET_PATTERN) {
        row = o->flags & GFX2_F_PAT_COLOR ? sizeof(active_pat->color) : sizeof(active_pat->mono);
        if (!gfx2_range(o->data, row, row, 1, user, 0)) return OS32_ERR_INVAL;
        e->plan.route = ROUTE_SW;
        e->how = GFX2_HOW_SW;
        return 0;
    }
    if (o->op != GFX2_OP_READBACK) {
        rc = gfx2_plan_surface(a, o->dst, caller->owner, 1, &e->dst, &e->dv);
        if (rc) return rc;
        if (o->op != GFX2_OP_LINE && (!o->dw || !o->dh)) return OS32_ERR_INVAL;
        e->clip = (struct gfx2_rect){0, 0, e->dst->w, e->dst->h};
        if (o->op != GFX2_OP_LINE)
            e->clip = intersect((struct gfx2_rect){o->dx, o->dy, o->dw, o->dh}, e->clip);
        if (o->flags & GFX2_F_CLIP)
            e->clip = intersect(e->clip, (struct gfx2_rect){o->cx, o->cy, o->cw, o->ch});
    }
    if (o->op == GFX2_OP_COPY || o->op == GFX2_OP_STRETCH || o->op == GFX2_OP_ROP4 ||
        o->op == GFX2_OP_ALPHA || o->op == GFX2_OP_READBACK) {
        rc = gfx2_plan_surface(a, o->src, caller->owner, 0, &e->src, &e->sv);
        if (rc) return rc;
        if (!o->sw || !o->sh || o->sx < 0 || o->sy < 0 ||
            (u32)o->sx + o->sw > e->src->w || (u32)o->sy + o->sh > e->src->h)
            return OS32_ERR_INVAL;
        if (o->op == GFX2_OP_READBACK) {
            e->clip = (struct gfx2_rect){o->sx, o->sy, o->sw, o->sh};
            h = o->sh;
        }
    }
    rc = gfx2_session_colors(a, &e->pal, &e->colors);
    if (rc) return rc;
    e->sv.pal = e->dv.pal = e->pal;
    struct gfx2_surf *target = e->dst ? e->dst : e->src;
    const struct gfx2_binding *binding = target->role == GFX2_ROLE_DRAW ?
        &a->head[target->head].binding : NULL;
    u32 format = binding ? binding->screen.transfer_fmt : target->fmt;
    if (binding && !binding->screen.display_fmt) format = GFX2_FMT_INDEX8;
    if (o->op == GFX2_OP_HOSTDATA || o->op == GFX2_OP_READBACK) {
        if (gfx2_fmt_info(format, &fmt)) return OS32_ERR_INVAL;
        row = (o->op == GFX2_OP_HOSTDATA ? o->dw : o->sw) * fmt.cpp;
    } else if (o->op == GFX2_OP_MONO || o->op == GFX2_OP_ROP4) row = (o->dw + 7u) / 8u;
    if (row && !gfx2_range(o->data, o->pitch, row, h, user, o->op == GFX2_OP_READBACK))
        return OS32_ERR_INVAL;
    e->cpu = (const u8 *)(uptr)o->data; e->cpu_pitch = o->pitch;

    if (binding && o->op == GFX2_OP_HOSTDATA && !binding->screen.display_fmt)
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < row; ++x)
                if (e->cpu[y * o->pitch + x] >= 16) return OS32_ERR_INVAL;
    if (binding && !binding->screen.display_fmt) e->planemask = 15;
    else if (!gfx2_fmt_info(format, &fmt))
        e->planemask = ~0u >> (32 - 8 * fmt.cpp);
    return 0;
}

int gfx2_plan_actual(struct gfx2_adapter *a, const GFX2_Op *o,
                     const struct gfx2_caller *caller, int user,
                     const struct gfx2_pattern *active_pat, struct gfx2_exec *e)
{
    int rc = gfx2_prepare_actual(a, o, caller, user, active_pat, e);
    if (rc || o->op == GFX2_OP_SET_PATTERN) return rc;
    rc = gfx2_plan_route(a, e);
    if (!rc && e->plan.route == ROUTE_SW && o->op == GFX2_OP_READBACK) {
        struct gfx2_fmt_info fmt;
        rc = gfx2_fmt_info(e->sv.fmt, &fmt);
        if (rc) return rc;
        u32 width = o->sw;
        while (width * fmt.cpp > 16383u) width /= 2;
        e->plan.tile_w = width;
        e->plan.tile_h = 1;
        e->plan.tile_bytes[0] = width * fmt.cpp;
        e->plan.get[0] = EDGE_CPU;
    }
    if (!rc && e->plan.route == ROUTE_SW) rc = gfx2_plan_overlap(e);
    return rc;
}

static int unregistered_mask(const struct gfx2_adapter *a, const struct gfx2_exec *e)
{
    struct gfx2_fmt_info fmt;
    return e->dst && !gfx2_fmt_info(e->dv.fmt, &fmt) &&
           e->planemask != (~0u >> (32 - 8 * fmt.cpp)) &&
           (!a->provider || !(a->provider->ext2d_hw & (1u << GFX2_EXT_MASKED_ROP)));
}

/* Keep the aliases for rows unless the backend accepts the entire operation. */
int gfx2_plan_draw_hw(struct gfx2_adapter *a, struct gfx2_exec *e)
{
    const GFX2_Op *o = e->op;
    if ((o->flags & (GFX2_F_SRCKEY | GFX2_F_DSTKEY)) ||
        (e->pat && (e->pat->bg.x & GFX2_CX_TRANSPARENT)) ||
        (o->op != GFX2_OP_FILL && o->op != GFX2_OP_COPY && o->op != GFX2_OP_STRETCH &&
         o->op != GFX2_OP_HOSTDATA &&
         !(o->op == GFX2_OP_MONO && !(o->bg.x & GFX2_CX_TRANSPARENT)))) return 0;
    struct gfx2_exec hw = *e;
    if (hw.dst->role == GFX2_ROLE_DRAW) {
        hw.dst = a->head[hw.dst->head].binding.backing;
        if (!hw.dst) return 0;
    }
    if (hw.src && hw.src->role == GFX2_ROLE_DRAW) {
        hw.src = a->head[hw.src->head].binding.backing;
        if (!hw.src) return 0;
    }
    if (unregistered_mask(a, &hw)) return 0;
    int rc = gfx2_check_exec(a, &hw, &hw.how);
    if (rc) return rc == OS32_ERR_NOSYS ? 0 : rc;
    if (hw.how == GFX2_HOW_HW) {
        hw.plan.route = ROUTE_HW;
        hw.plan.dense = 1;
        *e = hw;
    }
    return 0;
}

int gfx2_plan_route(struct gfx2_adapter *a, struct gfx2_exec *e)
{
    const GFX2_Op *o = e->op;
    struct gfx2_surf *draw = e->dst && e->dst->role == GFX2_ROLE_DRAW ? e->dst : e->src;
    int rc;
    if (e->clip.w <= 0 || e->clip.h <= 0) {
        e->plan.route = ROUTE_SW;
        e->how = GFX2_HOW_SW;
        return 0;
    }
    if (draw && draw->role == GFX2_ROLE_DRAW) {
        struct gfx2_binding *binding = &a->head[draw->head].binding;
        rc = gfx2_plan_draw_hw(a, e);
        if (rc || e->plan.route == ROUTE_HW) return rc;
        if (o->op == GFX2_OP_HOSTDATA || o->op == GFX2_OP_READBACK) {
            e->plan.route = ROUTE_SYNC;
            e->how = GFX2_HOW_SW;
            return 0;
        }
        rc = binding->ops->check_native(binding->screen.ctx, e, &e->how);
        if (!rc && e->how == GFX2_HOW_NOSUPPORT && binding->screen.display_fmt) {
            rc = gfx2_packed_check(a, e, &e->how);
            if (!rc && e->how != GFX2_HOW_NOSUPPORT) e->plan.route = ROUTE_BAND;
        } else if (!rc && e->how != GFX2_HOW_NOSUPPORT) {
            e->plan.route = ROUTE_NATIVE;
        }
        return rc;
    }
    if (unregistered_mask(a, e)) {
        if (gfx2_cpu_visible(e->dst) && (!e->src || gfx2_cpu_visible(e->src))) {
            e->how = GFX2_HOW_SW;
            e->plan.route = ROUTE_SW;
        }
        return 0;
    }
    rc = gfx2_check_exec(a, e, &e->how);
    if (!rc && e->how == GFX2_HOW_HW) e->plan.route = ROUTE_HW;
    if (!rc && e->how == GFX2_HOW_SW) e->plan.route = ROUTE_SW;
    return rc;
}

void gfx2_need_add(struct gfx2_need *n, const struct gfx2_plan *p)
{
    for (unsigned i = 0; i < 3; ++i) {
        if (n->tile_bytes[i] < p->tile_bytes[i]) n->tile_bytes[i] = p->tile_bytes[i];
        if (n->save_bytes[i] < p->save_bytes[i]) n->save_bytes[i] = p->save_bytes[i];
    }
}

void gfx2_work_free(struct gfx2_work *w)
{
    for (int i = 2; i >= 0; --i) {
        if (w->saved[i]) kfree(w->saved[i]);
        if (w->tile[i]) kfree(w->tile[i]);
    }
    kmemset(w, 0, sizeof(*w));
}

int gfx2_work_reserve(const struct gfx2_need *n, struct gfx2_work *w)
{
    kmemset(w, 0, sizeof(*w));
    for (unsigned i = 0; i < 3; ++i) {
        if (n->tile_bytes[i] && !(w->tile[i] = kmalloc(n->tile_bytes[i]))) goto fail;
        if (n->save_bytes[i] && !(w->saved[i] = kmalloc(n->save_bytes[i]))) goto fail;
    }
    return 0;
fail:
    gfx2_work_free(w);
    return OS32_ERR_NOSPC;
}

static unsigned surface_edge(const struct gfx2_surf *s, int write)
{
    if (!s) return EDGE_NONE;
    if (s->role == GFX2_ROLE_DRAW) return EDGE_ROWS;
    if (gfx2_cpu_visible(s)) return EDGE_CPU;
    return write ? EDGE_IFC : EDGE_PCI;
}

int gfx2_plan_band(struct gfx2_adapter *a, struct gfx2_ext_exec *r)
{
    struct gfx2_exec *e = &r->ex;
    const GFX2_Composite *c = r->cmd->code == GFX2_EXT_COMPOSITE ?
                              (const GFX2_Composite *)r->cmd : NULL;
    int read_dst = c ? c->rule != GFX2_RULE_CLEAR && c->rule != GFX2_RULE_SRC :
        (e->op->flags & GFX2_F_DSTKEY) || e->planemask != gfx2_surface_mask(a, e->dst) ||
        ((e->op->rop ^ (e->op->rop >> 1)) & 0x55);
    struct gfx2_plan *plan = &e->plan;
    plan->get[0] = surface_edge(e->src, 0);
    plan->get[1] = surface_edge(r->aux, 0);
    plan->get[2] = read_dst ? surface_edge(e->dst, 0) : EDGE_NONE;
    plan->put = surface_edge(e->dst, 1);
    for (unsigned i = 0; i < 4; ++i) {
        unsigned role = i == 3 ? 2 : i;
        if (!(i == 3 ? plan->put : plan->get[role])) continue;
        struct gfx2_rect rect = e->clip;
        const struct gfx2_surf *s = role == 2 ? e->dst : role == 1 ? r->aux : e->src;
        if (role != 2) {
            rect.x = c ? (rect.x - c->dx) + (role ? c->mx : c->sx) : rect.x - e->op->dx + e->op->sx;
            rect.y = c ? (rect.y - c->dy) + (role ? c->my : c->sy) : rect.y - e->op->dy + e->op->sy;
        }
        struct gfx2_fmt_info fmt;
        u32 format = gfx2_surface_format(a, s);
        if (gfx2_fmt_info(format ? format : GFX2_FMT_INDEX8, &fmt)) return OS32_ERR_INVAL;
        int rc = gfx2_transfer_check(a, r, role, i == 3, &rect, rect.w * fmt.cpp);
        if (rc == OS32_ERR_NOSYS) {
            plan->route = ROUTE_NONE;
            e->how = GFX2_HOW_NOSUPPORT;
        }
        if (rc) return rc;
    }
    return 0;
}

int gfx2_plan_save_input(const struct gfx2_exec *e, const struct gfx2_surf *s,
                         const struct gfx2_view *v, i32 x, i32 y, u32 *bytes)
{
    const struct gfx2_surf *d = e->dst;
    struct gfx2_fmt_info sf, df;
    if ((s->pool == GFX2_POOL_VRAM) != (d->pool == GFX2_POOL_VRAM) ||
        ((s->pool == GFX2_POOL_GART || d->pool == GFX2_POOL_GART) && s != d)) return 0;
    if (gfx2_fmt_info(s->fmt, &sf) || gfx2_fmt_info(d->fmt, &df)) return OS32_ERR_INVAL;
    unsigned long long src = s->pool == GFX2_POOL_VRAM ? s->gpu_off : (uptr)v->base;
    unsigned long long dst = d->pool == GFX2_POOL_VRAM ? d->gpu_off : (uptr)e->dv.base;
    src += (unsigned long long)y * s->pitch + x * sf.cpp;
    dst += (unsigned long long)e->clip.y * d->pitch + e->clip.x * df.cpp;
    u32 row = e->clip.w * sf.cpp;
    if (rows_overlap(src, row, s->pitch, e->clip.h, dst, e->clip.w * df.cpp, d->pitch, e->clip.h)) {
        if ((u32)e->clip.h > ~0u / row) return OS32_ERR_NOSPC;
        *bytes = row * e->clip.h;
    }
    return 0;
}
