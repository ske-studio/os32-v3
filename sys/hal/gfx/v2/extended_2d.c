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

static int readback_rows(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                         struct gfx2_work *work)
{
    const struct gfx2_exec *ex = &r->ex;
    const GFX2_Op *op = ex->op;
    u32 width = ex->plan.tile_w, cpp = ex->plan.tile_bytes[0] / width;
    for (u32 y = 0; y < op->sh; ++y) {
        u8 *row = (u8 *)(uptr)op->data + y * op->pitch;
        for (u32 x = 0; x < op->sw; x += width) {
            u32 n = op->sw - x;
            if (n > width) n = width;
            struct gfx2_rect rect = {op->sx + (i32)x, op->sy + (i32)y, n, 1};
            int rc = gfx2_transfer_rows(a, r, 0, 0, &rect, work->tile[0], n * cpp, work);
            if (rc) return rc;
            kmemcpy(row + x * cpp, work->tile[0], n * cpp);
        }
    }
    return 0;
}

int gfx2_run_sync(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                  struct gfx2_work *work, const struct native_changes *changed)
{
    (void)changed; /* DRAW rows are connected in F-1a. */
    const struct gfx2_exec *e = &r->ex;
    if (!r->cmd) return readback_rows(a, r, work);
    if (e->plan.route == ROUTE_NONE) return 0;
    int rc;
    if (e->plan.route == ROUTE_HW) {
        rc = gfx2_emit_hw(a, e, false);
        if (!rc) {
            u32 f = a->fence.issued;
            rc = a->be->kick(a->ctx);
            if (rc) gfx2_fence_commit_fail(a, f, NULL, NULL, rc);
            else rc = gfx2_fence_wait_k(a, f, EXT_WAIT_US);
        }
    } else {
        struct gfx2_ext_exec local = *r;
        rc = run_sw(&local, work);
        if (rc == OS32_ERR_STALE && a->state == GFX2_AD_OK) return rc;
    }
    if (rc && a->state == GFX2_AD_OK) gfx2_adapter_lost(a, 0);
    return rc ? OS32_ERR_IO : 0;
}

int gfx2_ext_2d(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                const GFX2_ExtHeader *cmd)
{
    union { GFX2_ExtHeader h; GFX2_MaskedRop m; GFX2_Composite c; } local;
    GFX2_ExtHeader header;
    if (!copy_caller_bytes(&caller->access, cmd, &header, sizeof(header))) return OS32_ERR_INVAL;
    u32 bytes = header.code == GFX2_EXT_MASKED_ROP ? sizeof(local.m) : sizeof(local.c);
    if ((header.code != GFX2_EXT_MASKED_ROP && header.code != GFX2_EXT_COMPOSITE) ||
        header.bytes != bytes || !copy_caller_bytes(&caller->access, cmd, &local, bytes) ||
        local.h.code != header.code || local.h.bytes != bytes) return OS32_ERR_INVAL;
    const struct gfx2_caller planner = {caller->access.app_id, caller->access.as, caller->access.owner};
    struct gfx2_ext_exec r;
    int rc = gfx2_plan_ext(a, &local.h, &planner, caller->access.origin == CALLER_USER, &r);
    if (rc || r.ex.plan.route == ROUTE_NONE) return rc;
    struct gfx2_need need = {0};
    struct gfx2_work work;
    gfx2_need_add(&need, &r.ex.plan);
    rc = gfx2_work_reserve(&need, &work);
    if (rc) return rc;
    rc = gfx2_run_sync(a, &r, &work, NULL);
    gfx2_work_free(&work);
    return rc;
}
