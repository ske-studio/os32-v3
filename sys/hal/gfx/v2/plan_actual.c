/* Plan one validated 80-byte operation before batch execution. */
#include "gfx2_sw.h"
#include "layer_private.h"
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
    if (display_busy(sid)) return OS32_ERR_BUSY;
    int rc;
    GfxSyncCtx *ctx;
    u32 mode;
    struct gfx2_surf *s = gfx2_surf_get(sid, owner, &rc);
    if (!s) return rc == OS32_ERR_INVAL ? OS32_ERR_BUSY : rc;
    if (s->raw) return OS32_ERR_NOSYS;
    if (s->fmt >= GFX2_FMT_Z16) return OS32_ERR_INVAL;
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
    if (layer_raw_busy(a, s)) return OS32_ERR_BUSY;
    if ((s->flags & GFX2_SF_ALIAS) && !gfx2_sync_get(a, s->head, &ctx, &mode) &&
        mode == GFXSYNC_DIRECT) v->sync = ctx;
    return 0;
}

/* Compare row intervals in a common address space. */
static __attribute__((noinline))
int rows_overlap(unsigned long long src, u32 sb, u32 sp, i32 sh,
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

/* Zero for disjoint inputs, positive for a move towards higher addresses. */
static int input_overlap(const struct gfx2_exec *e, const struct gfx2_surf *s,
                         const struct gfx2_view *v, const struct gfx2_rect *source,
                         u32 scpp, u32 dcpp)
{
    const struct gfx2_surf *d = e->dst;
    const struct gfx2_rect *c = &e->clip;
    if (s == d && s->fmt == GFX2_FMT_PLANAR4) {
        /* The physical pitch describes one bit plane, not the index rows. */
        if (source->x >= c->x + c->w || source->x + source->w <= c->x ||
            source->y >= c->y + c->h || source->y + source->h <= c->y) return 0;
        return (c->y != source->y ? c->y > source->y : c->x > source->x) ? 1 : -1;
    }
    if (s != d && ((s->role == GFX2_ROLE_DRAW && s->pool != GFX2_POOL_VRAM) ||
                   (d->role == GFX2_ROLE_DRAW && d->pool != GFX2_POOL_VRAM))) return 0;
    if ((s->pool == GFX2_POOL_VRAM) != (d->pool == GFX2_POOL_VRAM)) return 0;
    if ((s->pool == GFX2_POOL_GART || d->pool == GFX2_POOL_GART) && s != d) return 0;
    unsigned long long src = s->pool == GFX2_POOL_VRAM ? s->gpu_off : (uptr)v->base;
    unsigned long long dst = d->pool == GFX2_POOL_VRAM ? d->gpu_off : (uptr)e->dv.base;
    src += (unsigned long long)source->y * s->pitch + source->x * scpp;
    dst += (unsigned long long)c->y * d->pitch + c->x * dcpp;
    if (!rows_overlap(src, source->w * scpp, s->pitch, source->h,
                      dst, c->w * dcpp, d->pitch, c->h)) return 0;
    return dst > src ? 1 : -1;
}

int gfx2_plan_overlap(struct gfx2_exec *e)
{
    const GFX2_Op *o = e->op;
    const struct gfx2_surf *s = e->src, *d = e->dst;
    struct gfx2_fmt_info sf, df;
    if (!s || !d || !e->clip.w || !e->clip.h) return 0;
    if (gfx2_fmt_info(e->sv.fmt, &sf) || gfx2_fmt_info(e->dv.fmt, &df)) return OS32_ERR_INVAL;
    if (o->op == GFX2_OP_ROP4) plan_mask_overlap(e, df.cpp);
    int scaled = o->op == GFX2_OP_STRETCH || o->op == GFX2_OP_ALPHA;
    struct gfx2_rect source = scaled ? (struct gfx2_rect){o->sx, o->sy, o->sw, o->sh} :
        (struct gfx2_rect){o->sx + e->clip.x - o->dx, o->sy + e->clip.y - o->dy,
                           e->clip.w, e->clip.h};
    int order = input_overlap(e, s, &e->sv, &source, sf.cpp, df.cpp);
    if (order) {
        if (!scaled && s->fmt == d->fmt && s->pitch == d->pitch)
            e->plan.descending = order > 0;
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
        struct gfx2_rect bounds = {o->dx, o->dy, o->dw, o->dh};
        if (o->op == GFX2_OP_LINE) {
            struct gfx2_px_line l = gfx2_px_line_init(o->sx - o->dx, o->sy - o->dy);
            bounds.x = l.sx < 0 ? o->sx : o->dx; bounds.w = (l.xmajor ? l.major : l.minor) + 1;
            bounds.y = l.sy < 0 ? o->sy : o->dy; bounds.h = (l.xmajor ? l.minor : l.major) + 1;
        }
        e->clip = intersect(bounds, (struct gfx2_rect){0, 0, e->dst->w, e->dst->h});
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
            if (!gfx2_row_valid16(e->cpu + y * o->pitch, row)) return OS32_ERR_INVAL;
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
    if (!rc && (o->op == GFX2_OP_READBACK || e->plan.route == ROUTE_BAND)) {
        struct gfx2_ext_exec r = {.ex = *e};
        rc = gfx2_plan_band(a, &r);
        *e = r.ex;
        return rc == OS32_ERR_NOSYS ? 0 : rc;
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

static bool dense_output(const struct gfx2_exec *e)
{
    const GFX2_Op *o = e->op;
    if ((o->flags & (GFX2_F_SRCKEY | GFX2_F_DSTKEY)) ||
        (e->pat && e->pat->kind == 1 && (e->pat->bg.x & GFX2_CX_TRANSPARENT))) return false;
    return o->op == GFX2_OP_FILL || o->op == GFX2_OP_COPY || o->op == GFX2_OP_STRETCH ||
           o->op == GFX2_OP_HOSTDATA ||
           (o->op == GFX2_OP_MONO && !(o->bg.x & GFX2_CX_TRANSPARENT));
}

/* Keep the aliases for rows unless the backend accepts the entire operation. */
int gfx2_plan_draw_hw(struct gfx2_adapter *a, struct gfx2_exec *e)
{
    /* A sparse HW draw dirties the whole clip. Bands still need exact coverage. */
    const GFX2_Op *o = e->op;
    if (!dense_output(e) && !(e->dst && e->dst->role == GFX2_ROLE_DRAW &&
        (o->op == GFX2_OP_LINE || o->op == GFX2_OP_ROP4 || o->op == GFX2_OP_MONO)))
        return 0;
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

static bool band_surface(const struct gfx2_exec *e)   /* どちらかが VRAM で、両方が 2D の形式 */
{
    return ((e->dst && e->dst->pool == GFX2_POOL_VRAM) || (e->src && e->src->pool == GFX2_POOL_VRAM)) &&
           (!e->dst || (e->dv.fmt >= GFX2_FMT_INDEX8 && e->dv.fmt <= GFX2_FMT_L8)) &&
           (!e->src || (e->sv.fmt >= GFX2_FMT_INDEX8 && e->sv.fmt <= GFX2_FMT_L8));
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
            e->plan.route = o->op == GFX2_OP_HOSTDATA && (o->flags & GFX2_F_SRCKEY) &&
                            binding->backing ? ROUTE_BAND : ROUTE_SYNC;
            e->how = GFX2_HOW_SW;
            return 0;
        }
        rc = binding->ops->check_native(binding->screen.ctx, e, &e->how);
        if (!rc && e->how == GFX2_HOW_NOSUPPORT) {
            if (gfx2_surface_format(a, draw) == GFX2_FMT_INDEX8 && !e->pat) {
                if (o->op == GFX2_OP_FILL && o->rop == GFX2_ROP_PATCOPY && o->fg.v >= 256)
                    return OS32_ERR_INVAL;
                if (o->op == GFX2_OP_MONO &&
                    (o->fg.v >= 256 || (!(o->bg.x & GFX2_CX_TRANSPARENT) && o->bg.v >= 256)))
                    return OS32_ERR_INVAL;
            }
            e->plan.route = ROUTE_BAND;
            e->how = GFX2_HOW_SW;
        } else if (!rc) {
            e->plan.route = ROUTE_NATIVE;
        }
        return rc;
    }
    if (o->op == GFX2_OP_READBACK) {
        e->plan.route = ROUTE_HW;
        e->how = GFX2_HOW_HW;
        return 0;
    }
    if (unregistered_mask(a, e)) {
        if (gfx2_cpu_visible(e->dst) && (!e->src || gfx2_cpu_visible(e->src))) {
            e->how = GFX2_HOW_SW;
            e->plan.route = ROUTE_SW;
            return 0;
        }
    } else {
        rc = gfx2_check_exec(a, e, &e->how);
        if (rc) return rc;
        if (e->how == GFX2_HOW_HW) e->plan.route = ROUTE_HW;
        if (e->how == GFX2_HOW_SW) e->plan.route = ROUTE_SW;
        if (e->how != GFX2_HOW_NOSUPPORT) return 0;
    }
    if (band_surface(e)) {
        e->plan.route = ROUTE_BAND;
        e->how = GFX2_HOW_SW;
    }
    return 0;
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

/* Reverse the same grid, including its short last row or column. */
__attribute__((noinline))
bool gfx2_band_next(const struct gfx2_rect *clip, const struct gfx2_plan *p,
                    u32 *index, struct gfx2_rect *frag)
{
    struct gfx2_px_tile tile;
    if (!gfx2_px_next(clip->w, clip->h, p->tile_w, p->tile_h, p->descending, index, &tile))
        return false;
    *frag = (struct gfx2_rect){clip->x + tile.x, clip->y + tile.y, tile.w, tile.h};
    return true;
}

void gfx2_band_rect(const struct gfx2_ext_exec *r, const struct gfx2_plan *p, unsigned role,
                    const struct gfx2_rect *frag, struct gfx2_rect *out)
{
    const GFX2_Op *o = r->ex.op;
    (void)p;
    *out = *frag;
    if (role == 2 || (o && o->op == GFX2_OP_READBACK)) return;
    if (!o) {
        const GFX2_Composite *c = (const GFX2_Composite *)r->cmd;
        out->x = (frag->x - c->dx) + (role ? c->mx : c->sx);
        out->y = (frag->y - c->dy) + (role ? c->my : c->sy);
    } else if (o->op == GFX2_OP_STRETCH || o->op == GFX2_OP_ALPHA) {
        bool filter = o->flags & GFX2_F_FILTER;
        u32 x = frag->x - o->dx, y = frag->y - o->dy;
        out->w = gfx2_px_span(x, frag->w, o->sw, o->dw, filter, &out->x);
        out->h = gfx2_px_span(y, frag->h, o->sh, o->dh, filter, &out->y);
        out->x += o->sx;
        out->y += o->sy;
    } else {
        out->x += o->sx - o->dx;
        out->y += o->sy - o->dy;
    }
}

__attribute__((noinline))
u32 gfx2_band_cpp(const struct gfx2_ext_exec *r, unsigned role)
{
    const struct gfx2_view *v = role == 0 ? &r->ex.sv : role == 1 ? &r->av : &r->ex.dv;
    struct gfx2_fmt_info fmt;
    return gfx2_fmt_info(v->fmt, &fmt) ? 0 : fmt.cpp;
}

void gfx2_band_shape(const struct gfx2_ext_exec *r, struct gfx2_plan *p)
{
    const struct gfx2_rect *clip = &r->ex.clip;
    p->tile_w = clip->w;
    p->tile_h = p->dense ? clip->h : 1;
    for (;;) {
        bool fits = true;
        for (unsigned role = 0; role < 3; ++role) {
            if (!p->get[role] && !(role == 2 && p->put)) continue;
            u32 cpp = gfx2_band_cpp(r, role), index = 0, peak = 0;
            struct gfx2_rect frag, rect;
            while (gfx2_band_next(clip, p, &index, &frag)) {
                gfx2_band_rect(r, p, role, &frag, &rect);
                unsigned long long bytes = (unsigned long long)rect.w * rect.h * cpp;
                if (bytes >= GFX2_SW_ROW_BYTES) { fits = false; break; }
                if (bytes > peak) peak = bytes;
            }
            if (!fits) break;
            p->tile_bytes[role] = peak;
        }
        if (fits) return;
        if (p->tile_h > 1) p->tile_h /= 2;
        else p->tile_w /= 2;
    }
}

static int check_grid(struct gfx2_adapter *a, const struct gfx2_ext_exec *r)
{
    const struct gfx2_plan *p = &r->ex.plan;
    const GFX2_Op *o = r->ex.op;
    struct gfx2_rect frag, rect;
    /* Scaled GET: on the split axis a full tile has two possible spans
     * (difference of floors), plus at most two clamped end variants and
     * one short tail. Width splits only at tile_h == 1, so the other
     * axis is fixed or samples one or two rows. Checks ignore position. */
    u32 seen[5 * 2], count = 0;
    u32 index = 0;
    while (gfx2_band_next(&r->ex.clip, p, &index, &frag)) {
        for (unsigned i = 0; i < 4; ++i) {
            bool write = i == 3;
            unsigned role = write ? 2 : i;
            unsigned edge = write ? p->put : p->get[role];
            if (edge != EDGE_PCI && edge != EDGE_IFC) continue;
            bool scaled = role == 0 && o && (o->op == GFX2_OP_STRETCH || o->op == GFX2_OP_ALPHA);
            if (!scaled && ((frag.x != r->ex.clip.x && frag.w == p->tile_w) ||
                            (frag.y != r->ex.clip.y && frag.h == p->tile_h))) continue;
            if (write && !p->dense && (frag.x != r->ex.clip.x || frag.y != r->ex.clip.y)) continue;
            gfx2_band_rect(r, p, role, &frag, &rect);
            if (scaled) {
                u32 shape = (u32)rect.w << 16 | (u32)rect.h;
                unsigned j = 0;
                while (j < count && seen[j] != shape) ++j;
                if (j < count) continue;
                if (count < sizeof(seen) / sizeof(seen[0])) seen[count++] = shape;
            }
            u32 cpp = gfx2_band_cpp(r, role);
            int rc = gfx2_transfer_check(a, r, role, write, &rect, rect.w * cpp);
            if (rc) return rc;
            if (write && !p->dense && rect.w > 1) {
                rect.w = 1;
                rc = gfx2_transfer_check(a, r, role, write, &rect, cpp);
                if (rc) return rc;
            }
        }
    }
    return 0;
}

int gfx2_plan_band(struct gfx2_adapter *a, struct gfx2_ext_exec *r)
{
    struct gfx2_exec *e = &r->ex;
    struct gfx2_plan *p = &e->plan;
    const GFX2_Op *o = e->op;
    bool readback = o && o->op == GFX2_OP_READBACK;
    if (e->src && e->src->role == GFX2_ROLE_DRAW)
        e->sv.fmt = gfx2_surface_format(a, e->src) ?: GFX2_FMT_INDEX8;
    if (e->dst && e->dst->role == GFX2_ROLE_DRAW)
        e->dv.fmt = gfx2_surface_format(a, e->dst) ?: GFX2_FMT_INDEX8;
    p->get[0] = surface_edge(e->src, 0);
    p->get[1] = surface_edge(r->aux, 0);
    p->put = surface_edge(e->dst, 1);
    if (readback) {
        if (p->get[0] != EDGE_ROWS) p->get[0] = EDGE_PCI;
    } else if (o) {
        u32 depends = o->rop ^ (o->rop >> 1);
        if (o->op == GFX2_OP_ALPHA || (o->flags & GFX2_F_DSTKEY) ||
            e->planemask != gfx2_surface_mask(a, e->dst) ||
            (depends & 0x5555)) p->get[2] = surface_edge(e->dst, 0);
        p->dense = dense_output(e);
        /* Preserve the background once per band for transparent RAM glyphs. */
        if (!p->dense && o->op == GFX2_OP_MONO && p->put == EDGE_ROWS &&
            e->dst->pool == GFX2_POOL_SYSMEM) {
            p->get[2] = EDGE_ROWS;
            p->dense = 1;
        }
        if (!p->dense && !p->get[2] && o->op != GFX2_OP_LINE &&
            (e->dst->role == GFX2_ROLE_DRAW ? a->head[e->dst->head].binding.backing != NULL :
                                              e->dst->pool == GFX2_POOL_VRAM)) {
            p->get[2] = surface_edge(e->dst, 0);
            p->dense = 1;
        }
        int rc = gfx2_plan_overlap(e);
        if (rc) return rc;
    } else {
        const GFX2_Composite *c = (const GFX2_Composite *)r->cmd;
        if (c->rule == GFX2_RULE_DST) { p->route = ROUTE_NONE; return 0; }
        if (c->rule != GFX2_RULE_CLEAR && c->rule != GFX2_RULE_SRC)
            p->get[2] = surface_edge(e->dst, 0);
        p->dense = !r->aux && !p->get[2];
        for (unsigned role = 0; role < 2; ++role) {
            if (!p->get[role]) continue;
            struct gfx2_rect rect;
            gfx2_band_rect(r, p, role, &e->clip, &rect);
            int rc = gfx2_plan_save_input(e, role ? r->aux : e->src, role ? &r->av : &e->sv,
                                          rect.x, rect.y, &p->save_bytes[role]);
            if (rc) return rc;
        }
    }
    gfx2_band_shape(r, p);
    int rc = check_grid(a, r);
    if (rc == OS32_ERR_NOSYS) {
        if (readback && e->sv.fmt < GFX2_FMT_YUY2 && gfx2_cpu_visible(e->src)) {
            p->get[0] = EDGE_CPU;
            p->route = ROUTE_SW;
            e->how = GFX2_HOW_SW;
            return 0;
        }
        p->route = ROUTE_NONE;
        e->how = GFX2_HOW_NOSUPPORT;
    }
    return rc;
}

int gfx2_plan_save_input(const struct gfx2_exec *e, const struct gfx2_surf *s,
                         const struct gfx2_view *v, i32 x, i32 y, u32 *bytes)
{
    struct gfx2_fmt_info sf, df;
    if (gfx2_fmt_info(v->fmt, &sf) || gfx2_fmt_info(e->dv.fmt, &df)) return OS32_ERR_INVAL;
    struct gfx2_rect source = {x, y, e->clip.w, e->clip.h};
    if (input_overlap(e, s, v, &source, sf.cpp, df.cpp)) {
        u32 row = source.w * sf.cpp;
        if ((u32)e->clip.h > ~0u / row) return OS32_ERR_NOSPC;
        *bytes = row * e->clip.h;
    }
    return 0;
}
