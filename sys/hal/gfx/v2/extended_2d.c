#include "extended.h"
#include "gfx2_sw.h"
#include "os32_gfx2_ext2d.h"
#include "kstring.h"

#define EXT_WAIT_US 1000000u

static int is_draw(const struct gfx2_surf *s)
{
    return s && s->role == GFX2_ROLE_DRAW;
}

static int valid_2d_format(const struct gfx2_surf *s, u32 fmt)
{
    return fmt <= GFX2_FMT_L8 && (fmt != GFX2_FMT_PLANAR4 || is_draw(s));
}

static int input_fits(const struct gfx2_surf *s, i32 x, i32 y, u32 w, u32 h)
{
    return x >= 0 && y >= 0 && w <= s->w && h <= s->h &&
           (u32)x <= s->w - w && (u32)y <= s->h - h;
}

static int prepare_composite(struct gfx2_adapter *a, const GFX2_Composite *c,
                             const struct gfx2_caller *caller, struct gfx2_ext_exec *r)
{
    struct gfx2_exec *e = &r->ex;
    if (!c->dst || !c->w || !c->hgt || c->rule > GFX2_RULE_ADD ||
        c->src_kind > GFX2_SRC_SOLID || c->mask_kind > GFX2_MASK_COMPONENT)
        return OS32_ERR_INVAL;
    if (c->src_kind == GFX2_SRC_SOLID) {
        u32 alpha = c->solid >> 24;
        if (c->src || c->sx || c->sy || ((c->solid >> 16) & 255) > alpha ||
            ((c->solid >> 8) & 255) > alpha || (c->solid & 255) > alpha)
            return OS32_ERR_INVAL;
    } else if (!c->src || c->solid) return OS32_ERR_INVAL;
    if (c->mask_kind ? !c->mask : (c->mask || c->mx || c->my)) return OS32_ERR_INVAL;
    e->caller = caller;
    int rc = gfx2_plan_surface(a, c->dst, caller->owner, 1, &e->dst, &e->dv);
    if (rc) return rc;
    if (!valid_2d_format(e->dst, gfx2_surface_format(a, e->dst))) return OS32_ERR_INVAL;
    if (c->src) {
        rc = gfx2_plan_surface(a, c->src, caller->owner, 0, &e->src, &e->sv);
        if (rc) return rc;
        if (!input_fits(e->src, c->sx, c->sy, c->w, c->hgt) ||
            !valid_2d_format(e->src, gfx2_surface_format(a, e->src))) return OS32_ERR_INVAL;
    }
    if (c->mask) {
        rc = gfx2_plan_surface(a, c->mask, caller->owner, 0, &r->aux, &r->av);
        if (rc) return rc;
        if (!input_fits(r->aux, c->mx, c->my, c->w, c->hgt) ||
            gfx2_surface_format(a, r->aux) != (c->mask_kind == GFX2_MASK_A8 ?
                GFX2_FMT_A8 : GFX2_FMT_ARGB8888)) return OS32_ERR_INVAL;
    }
    long long right = (long long)c->dx + c->w, bottom = (long long)c->dy + c->hgt;
    if (right > e->dst->w) right = e->dst->w;
    if (bottom > e->dst->h) bottom = e->dst->h;
    i32 left = c->dx < 0 ? 0 : c->dx, top = c->dy < 0 ? 0 : c->dy;
    if (right > left && bottom > top)
        e->clip = (struct gfx2_rect){left, top, right - left, bottom - top};
    rc = gfx2_session_colors(a, &e->pal, &e->colors);
    e->dv.pal = e->sv.pal = r->av.pal = e->pal;
    return rc;
}

static int composite_hw(struct gfx2_adapter *a, const GFX2_Composite *c,
                        const struct gfx2_ext_exec *r, int check, u32 *how)
{
    GFX2_Composite copy = *c;
    struct gfx2_surf *surf[] = {r->ex.dst, r->ex.src, r->aux};
    unsigned long *sid[] = {&copy.dst, &copy.src, &copy.mask};
    struct gfx2_ext_ref ref[3];
    u32 n = 0;
    *how = GFX2_HOW_NOSUPPORT;
    for (u32 i = 0; i < 3; i++) {
        struct gfx2_surf *s = surf[i];
        if (!s) continue;
        if (is_draw(s)) s = a->head[s->head].binding.backing;
        if (!s || (i && s == ref[0].s)) return 0;
        ref[n] = (struct gfx2_ext_ref){.s = s, .access = i ? GFX2_CPU_R : GFX2_CPU_W};
        *sid[i] = ++n;
    }
    return gfx2_ext_single(a, &copy.h, ref, n, &r->ex.clip, check, how);
}

int gfx2_plan_ext(struct gfx2_adapter *a, const GFX2_ExtHeader *cmd,
                  const struct gfx2_caller *caller, int user, struct gfx2_ext_exec *r)
{
    *r = (struct gfx2_ext_exec){.cmd = cmd};
    struct gfx2_exec *e = &r->ex;
    int rc;
    if (cmd->code == GFX2_EXT_MASKED_ROP) {
        const GFX2_MaskedRop *m = (const GFX2_MaskedRop *)cmd;
        const GFX2_Op *op = &m->op;
        if ((op->op != GFX2_OP_FILL && op->op != GFX2_OP_COPY && op->op != GFX2_OP_LINE) ||
            (op->flags & GFX2_F_PAT)) return OS32_ERR_INVAL;
        rc = gfx2_prepare_actual(a, op, caller, user, NULL, e);
        if (rc) return rc;
        u32 dst_fmt = gfx2_surface_format(a, e->dst);
        if (!valid_2d_format(e->dst, dst_fmt)) return OS32_ERR_INVAL;
        if (e->src) {
            u32 src_fmt = gfx2_surface_format(a, e->src);
            if (src_fmt != dst_fmt || !valid_2d_format(e->src, src_fmt)) return OS32_ERR_INVAL;
        }
        e->planemask &= m->planemask;
        if (!e->planemask || !e->clip.w || !e->clip.h) return 0;
        if (is_draw(e->src) || is_draw(e->dst)) {
            rc = gfx2_plan_draw_hw(a, e);
            if (rc || e->plan.route == ROUTE_HW) return rc;
        } else {
            rc = gfx2_plan_route(a, e);
            if (rc || e->plan.route == ROUTE_HW) return rc;
            if (e->plan.route == ROUTE_SW) return gfx2_plan_overlap(e);
        }
    } else {
        const GFX2_Composite *c = (const GFX2_Composite *)cmd;
        rc = prepare_composite(a, c, caller, r);
        if (rc || !e->clip.w || !e->clip.h) return rc;
        u32 how;
        rc = composite_hw(a, c, r, 1, &how);
        if (rc) return rc;
        if (how == GFX2_HOW_HW) {
            e->plan.route = ROUTE_HW;
            e->how = how;
            return 0;
        }
        if (!is_draw(e->dst) && gfx2_cpu_visible(e->dst) &&
            (!e->src || (!is_draw(e->src) && gfx2_cpu_visible(e->src))) &&
            (!r->aux || (!is_draw(r->aux) && gfx2_cpu_visible(r->aux)))) {
            e->plan.route = ROUTE_SW;
            e->how = GFX2_HOW_SW;
            if (c->rule == GFX2_RULE_DST) return 0;
            if (e->src) rc = gfx2_plan_save_input(e, e->src, &e->sv,
                (e->clip.x - c->dx) + c->sx, (e->clip.y - c->dy) + c->sy, &e->plan.save_bytes[0]);
            if (!rc && r->aux) rc = gfx2_plan_save_input(e, r->aux, &r->av,
                (e->clip.x - c->dx) + c->mx, (e->clip.y - c->dy) + c->my, &e->plan.save_bytes[1]);
            return rc;
        }
    }
    e->plan.route = ROUTE_BAND;
    e->how = GFX2_HOW_SW;
    return gfx2_plan_band(a, r);
}

static int run_sw(struct gfx2_ext_exec *r, struct gfx2_work *work)
{
    struct gfx2_exec *e = &r->ex;
    struct gfx2_rect touched = {0};
    struct gfx2_surf *src = e->src != e->dst ? e->src : NULL;
    struct gfx2_surf *aux = r->aux != e->dst && r->aux != src ? r->aux : NULL;
    u32 access = GFX2_CPU_W | (e->src == e->dst || r->aux == e->dst ? GFX2_CPU_R : 0);
    int rc = gfx2_cpu_begin(e->dst, access, EXT_WAIT_US);
    if (rc) return rc;
    if (src && (rc = gfx2_cpu_begin(src, GFX2_CPU_R, EXT_WAIT_US))) goto end_dst;
    if (aux && (rc = gfx2_cpu_begin(aux, GFX2_CPU_R, EXT_WAIT_US))) goto end_src;
    const GFX2_Composite *c = r->cmd->code == GFX2_EXT_COMPOSITE ? (const GFX2_Composite *)r->cmd : NULL;
    if (work->saved[0]) {
        struct gfx2_rect rect = c ? (struct gfx2_rect){(e->clip.x - c->dx) + c->sx,
            (e->clip.y - c->dy) + c->sy, e->clip.w, e->clip.h} :
            (struct gfx2_rect){e->op->sx, e->op->sy, e->op->sw, e->op->sh};
        rc = gfx2_snapshot(&e->sv, &rect, work->saved[0]);
    }
    if (!rc && work->saved[1]) {
        struct gfx2_rect rect = {(e->clip.x - c->dx) + c->mx,
            (e->clip.y - c->dy) + c->my, e->clip.w, e->clip.h};
        rc = gfx2_snapshot(&r->av, &rect, work->saved[1]);
    }
    if (!rc) rc = c ? gfx2_run_composite(r, &touched) : gfx2_run_masked(e, &touched);
    if (rc) rc = OS32_ERR_IO;
    if (aux) gfx2_cpu_end(aux, GFX2_CPU_R, NULL);
end_src:
    if (src) gfx2_cpu_end(src, GFX2_CPU_R, NULL);
end_dst:
    gfx2_cpu_end(e->dst, access, &touched);
    return rc;
}

int gfx2_emit_sync(struct gfx2_adapter *a, const struct gfx2_exec *e)
{
    int rc = gfx2_emit_hw(a, e, false);
    if (rc) return rc;
    u32 f = a->fence.issued;
    rc = a->be->kick(a->ctx);
    if (rc) gfx2_fence_commit_fail(a, f, NULL, NULL, rc);
    else rc = gfx2_fence_wait_k(a, f, EXT_WAIT_US);
    return rc;
}

struct band_output {
    struct gfx2_adapter *adapter;
    const struct gfx2_ext_exec *request;
    struct gfx2_work *work;
    const struct gfx2_view *view;
    const struct native_changes *changed;
};

static int mark_run(void *ctx, const struct gfx2_rect *rect)
{
    const struct native_changes *changed = ctx;
    changed->rect(changed->ctx, rect);
    return 0;
}

static int put_band(void *ctx, const struct gfx2_rect *rect)
{
    struct band_output *out = ctx;
    u32 cpp = gfx2_band_cpp(out->request, 2);
    u8 *data = gfx2_view_at(out->view, rect->x, rect->y, cpp);
    u32 pitch = out->request->ex.plan.put == EDGE_ROWS ? out->view->pitch : rect->w * cpp;
    int rc = gfx2_transfer_rows(out->adapter, out->request, 2, 1, rect, data, pitch, out->work);
    if (!rc && out->changed) out->changed->rect(out->changed->ctx, rect);
    return rc;
}

static void extend_bounds(void *ctx, const struct gfx2_rect *r)
{
    struct gfx2_rect *t = ctx;
    if (!t->h) { *t = *r; return; }
    i32 right = t->x + t->w, bottom = t->y + t->h;
    if (r->x < t->x) t->x = r->x;
    if (r->y < t->y) t->y = r->y;
    if (r->x + r->w > right) right = r->x + r->w;
    if (r->y + r->h > bottom) bottom = r->y + r->h;
    t->w = right - t->x;
    t->h = bottom - t->y;
}

/* READBACK and overlapping inputs both collect GETs into a pitched view. */
static int collect_rows(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                        struct gfx2_work *work, unsigned role, struct gfx2_view *v)
{
    const struct gfx2_exec *e = &r->ex;
    struct gfx2_rect frag, rect, full;
    u32 index = 0, cpp = gfx2_band_cpp(r, role);
    gfx2_band_rect(r, &e->plan, role, &e->clip, &full);
    bool readback = e->op && e->op->op == GFX2_OP_READBACK;
    v->base = readback ? (u8 *)(uptr)e->op->data : work->saved[role];
    v->ox = full.x;
    v->oy = full.y;
    v->pitch = readback ? e->op->pitch : full.w * cpp;
    v->sync = NULL;
    while (gfx2_band_next(&e->clip, &e->plan, &index, &frag)) {
        gfx2_band_rect(r, &e->plan, role, &frag, &rect);
        u32 pitch = rect.w * cpp;
        int rc = gfx2_transfer_rows(a, r, role, 0, &rect, work->tile[role], pitch, work);
        if (rc) return rc;
        for (i32 y = 0; y < rect.h; ++y)
            kmemcpy(gfx2_view_at(v, rect.x, rect.y + y, cpp), work->tile[role] + y * pitch, pitch);
    }
    return 0;
}

static int run_bands(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                     struct gfx2_work *work, const struct native_changes *changed)
{
    struct gfx2_ext_exec local = *r;
    struct gfx2_exec *e = &local.ex;
    struct gfx2_view *views[] = {&e->sv, &local.av, &e->dv};
    struct band_output out = {a, r, work, &e->dv, changed};
    const struct gfx2_runs runs = {&out, put_band};
    const struct gfx2_plan *p = &e->plan;
    gfx2_sw_fn pixels = !r->cmd ? gfx2_sw_select(e) : gfx2_run_masked;
    /* rows accepts a pitched source. Keep sync, conversion and overlap on tiles. */
    if (pixels == gfx2_sw_copy && p->put == EDGE_ROWS && p->get[0] == EDGE_CPU &&
        e->src->pool == GFX2_POOL_SYSMEM && !e->sv.sync && !p->save_bytes[0] &&
        !p->descending && !p->get[2] && gfx2_same_format(e)) {
        int rc = gfx2_cpu_begin(e->src, GFX2_CPU_R, EXT_WAIT_US);
        if (rc) return rc;
        const GFX2_Op *o = e->op;
        out.view = &e->sv;
        e->sv.ox = o->dx - o->sx;
        e->sv.oy = o->dy - o->sy;
        u32 index = 0;
        struct gfx2_rect frag;
        while (!rc && gfx2_band_next(&e->clip, p, &index, &frag))
            rc = put_band(&out, &frag);
        gfx2_cpu_end(e->src, GFX2_CPU_R, NULL);
        return rc;
    }
    /* Transfer a whole glyph band, but never present its transparent holes. */
    const struct gfx2_runs ink = {(void *)changed, mark_run};
    if (p->dense && e->op && e->op->op == GFX2_OP_MONO &&
        (e->op->bg.x & GFX2_CX_TRANSPARENT) && p->put == EDGE_ROWS) {
        if (changed) e->runs = &ink;
        out.changed = NULL;
    } else if (!p->dense) e->runs = &runs;
    for (unsigned role = 0; role < 2; ++role) {
        if (!p->get[role] || !p->save_bytes[role]) continue;
        int rc = collect_rows(a, r, work, role, views[role]);
        if (rc) return rc;
    }
    u32 index = 0;
    struct gfx2_rect frag, rect, touched;
    while (gfx2_band_next(&r->ex.clip, p, &index, &frag)) {
        for (unsigned role = 0; role < 3; ++role) {
            if (p->save_bytes[role] || (!p->get[role] && role != 2)) continue;
            gfx2_band_rect(r, p, role, &frag, &rect);
            struct gfx2_view *v = views[role];
            v->base = work->tile[role];
            v->ox = rect.x;
            v->oy = rect.y;
            v->pitch = rect.w * gfx2_band_cpp(r, role);
            v->sync = NULL;
            if (p->get[role]) {
                int rc = gfx2_transfer_rows(a, r, role, 0, &rect, v->base, v->pitch, work);
                if (rc) return rc;
            }
        }
        e->clip = frag;
        int rc = e->op ? pixels(e, &touched) : gfx2_run_composite(&local, &touched);
        if (!rc && p->dense) rc = put_band(&out, &frag);
        if (rc) return rc;
    }
    return 0;
}

int gfx2_run_sync(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                  struct gfx2_work *work, const struct native_changes *changed)
{
    const struct gfx2_exec *e = &r->ex;
    if (e->op && e->op->op == GFX2_OP_READBACK) {
        struct gfx2_view output;
        return collect_rows(a, r, work, 0, &output);
    }
    if (e->plan.route == ROUTE_NONE) return 0;
    int rc;
    if (e->plan.route == ROUTE_HW) {
        rc = gfx2_emit_sync(a, e);
    } else if (e->plan.route == ROUTE_BAND) {
        struct gfx2_rect bounds = {0};
        const struct native_changes ordinary = {&bounds, extend_bounds};
        bool cpu = e->plan.put == EDGE_CPU;
        rc = cpu ? gfx2_cpu_begin(e->dst, GFX2_CPU_W, EXT_WAIT_US) : 0;
        if (!rc) {
            rc = run_bands(a, r, work, cpu ? &ordinary : changed);
            if (cpu) gfx2_cpu_end(e->dst, GFX2_CPU_W, &bounds);
        }
        if (rc == OS32_ERR_STALE && a->state == GFX2_AD_OK) return rc;
    } else {
        struct gfx2_ext_exec local = *r;
        rc = run_sw(&local, work);
        if (rc == OS32_ERR_STALE && a->state == GFX2_AD_OK) return rc;
    }
    if (rc && a->state == GFX2_AD_OK) gfx2_adapter_lost(a, 0);
    return rc ? OS32_ERR_IO : 0;
}

static int pal_blit(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                    const GFX2_ExtHeader *cmd)
{
    static GFX2_PalBlit p;
    if (!copy_caller_bytes(&caller->access, cmd, &p, sizeof(p)) ||
        p.h.code != GFX2_EXT_PAL_BLIT || p.h.bytes != sizeof(p) ||
        p.op.op != GFX2_OP_STRETCH || (p.op.flags & ~GFX2_F_CLIP)) return OS32_ERR_INVAL;
    const struct gfx2_caller planner = {caller->access.app_id, caller->access.as, caller->access.owner};
    struct gfx2_exec e;
    int rc = gfx2_prepare_actual(a, &p.op, &planner, caller->access.origin == CALLER_USER, NULL, &e);
    if (rc) return rc;
    u32 fmt = gfx2_surface_format(a, e.dst);
    if (is_draw(e.src) || e.src->fmt != GFX2_FMT_INDEX8 ||
        (fmt != GFX2_FMT_RGB565 && fmt != GFX2_FMT_XRGB8888)) return OS32_ERR_INVAL;
    if (e.clip.w <= 0 || e.clip.h <= 0) return 0;
    struct gfx2_binding *binding = is_draw(e.dst) ? &a->head[e.dst->head].binding : NULL;
    struct gfx2_surf *dst = binding ? binding->backing : e.dst;
    if (!dst) return OS32_ERR_NOSYS;
    p.op.dst = 1;
    p.op.src = 2;
    struct gfx2_ext_ref ref[] = {{.s = dst, .access = GFX2_CPU_W},
                                {.s = e.src, .access = GFX2_CPU_R}};
    u32 how;
    rc = gfx2_ext_single(a, &p.h, ref, 2, &e.clip, 0, &how);
    if (!rc && binding) gfx2_dirty_mark(binding, &e.clip);
    return rc;
}

int gfx2_ext_2d(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                const GFX2_ExtHeader *cmd)
{
    union { GFX2_ExtHeader h; GFX2_MaskedRop m; GFX2_Composite c; } local;
    GFX2_ExtHeader header;
    if (!copy_caller_bytes(&caller->access, cmd, &header, sizeof(header))) return OS32_ERR_INVAL;
    if (header.code == GFX2_EXT_PAL_BLIT) return pal_blit(caller, a, cmd);
    u32 bytes = header.code == GFX2_EXT_MASKED_ROP ? sizeof(local.m) : sizeof(local.c);
    if ((header.code != GFX2_EXT_MASKED_ROP && header.code != GFX2_EXT_COMPOSITE) ||
        header.bytes != bytes || !copy_caller_bytes(&caller->access, cmd, &local, bytes) ||
        local.h.code != header.code || local.h.bytes != bytes) return OS32_ERR_INVAL;
    const struct gfx2_caller planner = {caller->access.app_id, caller->access.as, caller->access.owner};
    struct gfx2_ext_exec r;
    int rc = gfx2_plan_ext(a, &local.h, &planner, caller->access.origin == CALLER_USER, &r);
    if (rc || r.ex.plan.route == ROUTE_NONE) return rc;
    if (local.h.code == GFX2_EXT_COMPOSITE && r.ex.plan.route == ROUTE_HW) {
        u32 how;
        rc = composite_hw(a, &local.c, &r, 0, &how);
        if (!rc && is_draw(r.ex.dst))
            gfx2_dirty_mark(&a->head[r.ex.dst->head].binding, &r.ex.clip);
        return rc;
    }
    if (local.h.code == GFX2_EXT_MASKED_ROP && r.ex.plan.route != ROUTE_HW) {
        rc = gfx2_dkey_run(a, &r.ex);
        if (!rc) rc = gfx2_fence_wait_k(a, a->fence.issued, EXT_WAIT_US);
        gfx2_dkey_end();
        if (rc != OS32_ERR_NOSYS) return rc ? OS32_ERR_IO : 0;
    }
    struct gfx2_need need = {0};
    struct gfx2_work work;
    gfx2_need_add(&need, &r.ex.plan);
    rc = gfx2_work_reserve(&need, &work);
    if (rc) return rc;
    struct native_changes changed = {0};
    if (r.ex.plan.put == EDGE_ROWS)
        changed = (struct native_changes){&a->head[r.ex.dst->head].binding, gfx2_dirty_mark};
    rc = gfx2_run_sync(a, &r, &work, changed.rect ? &changed : NULL);
    gfx2_work_free(&work);
    return rc;
}
