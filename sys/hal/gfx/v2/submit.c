/* HAL v2 C9: validate a stable batch before executing it (§5-3). */
#include "gfx2_sw.h"
#include "layer_private.h"
#include "kstring.h"
#include "sys/kern/exec/exec.h"

#define GFX2_SUBMIT_DL 1000000UL
#define PATTERN_SIDE 8u
static GFX2_Op k_ops[GFX2_MAX_CMDS];
static struct gfx2_exec execs[GFX2_MAX_CMDS];
static struct gfx2_pattern pattern;

/* Distinguish an execution fault from a refusal even when the adapter was already lost. */
enum { RUN_FAULT = 1 };

static int run_fault(struct gfx2_adapter *a)
{
    gfx2_adapter_lost(a, 0);
    return RUN_FAULT;
}

static int run_draw(struct gfx2_binding *binding, const struct gfx2_exec *ex)
{
    const GFX2_Op *op = ex->op;
    struct gfx2_rect r = ex->clip;
    u8 *data = (u8 *)(uptr)op->data;
    if (op->op != GFX2_OP_HOSTDATA) {
        const struct native_changes changes = {binding, gfx2_dirty_mark};
        return binding->ops->run_native(binding->screen.ctx, ex, &changes);
    }
    if (!r.w || !r.h) return 0;
    u32 format = binding->screen.display_fmt ? binding->screen.transfer_fmt : GFX2_FMT_INDEX8;
    struct gfx2_fmt_info fmt;
    if (gfx2_fmt_info(format, &fmt)) return OS32_ERR_INVAL;
    data += (r.y - op->dy) * op->pitch + (r.x - op->dx) * fmt.cpp;
    if (!(op->flags & GFX2_F_SRCKEY)) {
        int rc = binding->ops->rows(binding->screen.ctx, 1, &r, data, op->pitch);
        if (!rc) gfx2_dirty_mark(binding, &r);
        return rc;
    }
    for (int y = 0; y < r.h; ++y, data += op->pitch) {
        int start = 0;
        for (int x = 0; x <= r.w; ++x) {
            if (x < r.w) {
                u32 pixel = gfx2_px_read(data + x * fmt.cpp, format);
                if (pixel < op->skey.v || pixel > op->skey.x) continue;
            }
            if (x > start) {
                struct gfx2_rect run = {r.x + start, r.y + y, x - start, 1};
                int rc = binding->ops->rows(binding->screen.ctx, 1, &run, data + start * fmt.cpp, op->pitch);
                if (rc) return rc;
                gfx2_dirty_mark(binding, &run);
            }
            start = x + 1;
        }
    }
    return 0;
}

int gfx2_snapshot(struct gfx2_view *v, const struct gfx2_rect *rect, u8 *saved)
{
    struct gfx2_fmt_info fmt;
    int rc = gfx2_fmt_info(v->fmt, &fmt);
    if (rc) return rc;
    u32 pitch = rect->w * fmt.cpp;
    for (i32 i = 0; i < rect->h; ++i) {
        u8 *row = saved + i * pitch;
        if (v->sync) {
            rc = gfxsync_read_rows(v->sync, rect->x, rect->y + i, rect->w, 1, row, pitch);
            if (rc) return rc;
        } else kmemcpy(row, gfx2_view_at(v, rect->x, rect->y + i, fmt.cpp), pitch);
    }
    v->base = saved;
    v->ox = rect->x;
    v->oy = rect->y;
    v->pitch = pitch;
    v->sync = NULL;
    return 0;
}

static int save_source(struct gfx2_exec *ex, struct gfx2_work *work)
{
    const GFX2_Op *o = ex->op;
    const struct gfx2_rect rect = {o->sx, o->sy, o->sw, o->sh};
    return gfx2_snapshot(&ex->sv, &rect, work->saved[0]);
}

static void save_mask(struct gfx2_exec *ex, u8 *saved)
{
    u32 height = ex->op->dh;
    u32 pitch = ex->plan.save_bytes[1] / height;
    for (u32 row = 0; row < height; ++row)
        kmemcpy(saved + row * pitch, ex->cpu + row * ex->cpu_pitch, pitch);
    ex->cpu = saved;
    ex->cpu_pitch = pitch;
}

int gfx2_emit_hw(struct gfx2_adapter *a, const struct gfx2_exec *ex, bool batch)
{
    u32 f = gfx2_fence_reserve(a);
    if (!f) return OS32_ERR_STALE;
    int rc = a->be->emit(a->ctx, ex, f);
    if (batch && (rc == OS32_ERR_INVAL || rc == OS32_ERR_NOSYS)) {
        gfx2_fence_abandon(a, f); return rc;
    }
    if (rc) {
        gfx2_fence_commit_fail(a, f, ex->dst, ex->src, rc);
        return rc;
    }
    rc = gfx2_fence_commit(a, f, ex->dst, ex->src);
    if (!rc && ex->plan.dense && ex->op->dst != ex->dst->sid) {
        for (u32 h = 0; h < a->heads; ++h) {
            struct gfx2_binding *b = &a->head[h].binding;
            if (b->backing == ex->dst) gfx2_dirty_mark(b, &ex->clip);
        }
    }
    return rc;
}

gfx2_sw_fn gfx2_sw_select(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    gfx2_sw_fn fn = gfx2_sw_table[o->op];
    if (o->op == GFX2_OP_COPY && (o->flags & (GFX2_F_SRCKEY | GFX2_F_DSTKEY))) fn = gfx2_sw_ckey;
    else if ((o->op == GFX2_OP_FILL && (o->rop != GFX2_ROP_PATCOPY || ex->pat)) ||
             (o->op == GFX2_OP_COPY && (o->rop != GFX2_ROP_SRCCOPY || ex->pat))) fn = gfx2_sw_rop;
    return fn;
}

static int run_one(struct gfx2_adapter *a, const struct gfx2_exec *original,
                   struct gfx2_work *work)
{
    struct gfx2_exec ex = *original;
    struct gfx2_pattern pat;
    const GFX2_Op *o = ex.op;
    struct gfx2_rect touched = {0};
    int rc;
    u32 da = GFX2_CPU_W;
    if (o->op == GFX2_OP_SET_PATTERN) {
        pattern.kind = o->flags & GFX2_F_PAT_COLOR ? 2 : 1;
        pattern.fg = o->fg; pattern.bg = o->bg;
        kmemcpy(pattern.kind == 2 ? (void *)pattern.color : (void *)pattern.mono,
                (const void *)(uptr)o->data, pattern.kind == 2 ? sizeof(pattern.color) : sizeof(pattern.mono));
        return 0;
    }
    if (ex.clip.w <= 0 || ex.clip.h <= 0) return 0;
    struct gfx2_surf *draw = ex.dst && ex.dst->role == GFX2_ROLE_DRAW ? ex.dst : ex.src;
    if (o->op == GFX2_OP_READBACK) {
        struct gfx2_ext_exec r = {.ex = ex};
        if (ex.plan.get[0] == EDGE_CPU) {
            rc = gfx2_cpu_begin(ex.src, GFX2_CPU_R, GFX2_SUBMIT_DL);
            if (rc) return rc;
        }
        rc = gfx2_run_sync(a, &r, work, NULL);
        if (ex.plan.get[0] == EDGE_CPU) gfx2_cpu_end(ex.src, GFX2_CPU_R, NULL);
        if (rc == OS32_ERR_STALE && a->state == GFX2_AD_OK) return rc;
        if (rc) return run_fault(a);
        return 0;
    }
    if (ex.plan.route == ROUTE_NATIVE || ex.plan.route == ROUTE_SYNC) {
        if (ex.plan.route == ROUTE_SYNC) {
            rc = gfx2_draw_wait(&a->head[draw->head].binding);
            if (rc) return rc;
        }
        rc = run_draw(&a->head[draw->head].binding, &ex);
        if (rc) return run_fault(a);
        return 0;
    }
    if (ex.pat) {
        struct gfx2_fmt_info fmt;
        pat = pattern;
        if (pat.kind == 2) {
            rc = gfx2_fmt_info(ex.dv.fmt, &fmt);
            if (rc) return run_fault(a);
            u32 mask = fmt.cpp == 4 ? ~0UL : (1UL << (fmt.cpp * 8)) - 1;
            for (u32 i = 0; i < PATTERN_SIDE * PATTERN_SIDE; i++) pat.color[i] &= mask;
        }
        ex.pat = &pat;
    }
    if (ex.plan.route == ROUTE_BAND) {
        struct gfx2_binding *dst = ex.dst->role == GFX2_ROLE_DRAW ?
            &a->head[ex.dst->head].binding : NULL;
        const struct native_changes changes = {dst, gfx2_dirty_mark};
        struct gfx2_ext_exec r = {.ex = ex};
        if (ex.plan.save_bytes[1]) save_mask(&r.ex, work->saved[1]);
        return gfx2_run_sync(a, &r, work, dst ? &changes : NULL);
    }
    if (ex.plan.route == ROUTE_HW) return gfx2_emit_hw(a, &ex, true);
    if (ex.src == ex.dst) da |= GFX2_CPU_R;
    rc = gfx2_cpu_begin(ex.dst, da, GFX2_SUBMIT_DL);
    if (rc) return rc;
    if (ex.src && ex.src != ex.dst) {
        rc = gfx2_cpu_begin(ex.src, GFX2_CPU_R, GFX2_SUBMIT_DL);
        if (rc) { gfx2_cpu_end(ex.dst, da, &touched); return rc; }
    }
    gfx2_sw_fn fn = gfx2_sw_select(&ex);
    if (ex.plan.save_bytes[0]) rc = save_source(&ex, work);
    if (!rc && ex.plan.save_bytes[1]) save_mask(&ex, work->saved[1]);
    if (!rc) rc = fn(&ex, &touched);
    if (ex.src && ex.src != ex.dst) gfx2_cpu_end(ex.src, GFX2_CPU_R, 0);
    gfx2_cpu_end(ex.dst, da, &touched);
    return rc ? run_fault(a) : 0;
}

int gfx2_submit(u32 adapter, const GFX2_Op *ops, u32 n, u32 gen, u32 *done, u32 *fence)
{
    int user = ring3_call_from_user(), rc = 0;
    u32 k_done = 0, k_fence, k_hw = 0;
    struct gfx2_adapter *a;
    struct gfx2_caller caller;
    struct gfx2_need need = {0};
    struct gfx2_work work;
    if (!done || !fence || (user &&
        (!ring3_user_range_writable((u32)(uptr)done, sizeof(*done)) ||
         !ring3_user_range_writable((u32)(uptr)fence, sizeof(*fence))))) return OS32_ERR_INVAL;
    a = gfx2_adapter_get(adapter);
    if (!a) return OS32_ERR_INVAL;
    if (!(a->flags & GFX2_AF_ACTIVE)) return OS32_ERR_NOSYS;
    if (gen != a->gen) return OS32_ERR_STALE;
    if (n > GFX2_MAX_CMDS || (n && !gfx2_range((u32)(uptr)ops, n * sizeof(*ops),
        n * sizeof(*ops), 1, user, 0))) return OS32_ERR_INVAL;
    k_fence = a->fence.issued;
    if (!n) goto out;
    if (gfx2_caller_get(&caller)) return OS32_ERR_INVAL;
    kmemcpy(k_ops, ops, n * sizeof(*ops));
    kmemset(&pattern, 0, sizeof(pattern));
    for (u32 i = 0; i < n; i++) {
        const GFX2_Op *o = &k_ops[i];
        rc = gfx2_plan_actual(a, o, &caller, user, &pattern, &execs[i]);
        if (!rc && o->op == GFX2_OP_SET_PATTERN) {
            pattern.kind = o->flags & GFX2_F_PAT_COLOR ? 2 : 1;
            pattern.fg = o->fg; pattern.bg = o->bg;
        }
        if (!rc && execs[i].how == GFX2_HOW_NOSUPPORT) rc = OS32_ERR_NOSYS;
        if (rc) goto out;
        gfx2_need_add(&need, &execs[i].plan);
    }
    struct layer_direct direct;
    direct.nheads = 0;
    for (u32 i = 0; i < n; ++i) {
        const struct gfx2_exec *e = &execs[i];
        const GFX2_Op *o = e->op;
        if (e->dst) rc = layer_direct_add(&direct, e->dst, &e->clip, GFX2_CPU_W);
        if (rc) goto out;
        if (!e->src) continue;
        struct gfx2_rect src = e->clip;
        if (o->op == GFX2_OP_STRETCH || o->op == GFX2_OP_ALPHA)
            src = (struct gfx2_rect){o->sx, o->sy, o->sw, o->sh};
        else if (o->op != GFX2_OP_READBACK) {
            src.x += o->sx - o->dx;
            src.y += o->sy - o->dy;
        }
        rc = layer_direct_add(&direct, e->src, &src, GFX2_CPU_R);
        if (rc) goto out;
    }
    rc = gfx2_work_reserve(&need, &work);
    if (rc) goto out;
    if (direct.nheads) {
        rc = layer_direct_begin(&direct, GFX2_SUBMIT_DL);
        if (rc) goto finish;
    }
    kmemset(&pattern, 0, sizeof(pattern));
    for (u32 i = 0; i < n; i++) {
        rc = run_one(a, &execs[i], &work);
        if (rc) {
            /* Only an abandoned emit or an existing stale dependency is recoverable. */
            if (a->gen != gen || (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS &&
                                  rc != OS32_ERR_STALE)) rc = OS32_ERR_IO;
            break;
        }
        k_done = i + 1;
        k_hw += execs[i].how == GFX2_HOW_HW;
    }
    if (k_hw && a->state == GFX2_AD_OK) {
        int kick_rc = a->be->kick(a->ctx);
        if (kick_rc) {
            gfx2_fence_commit_fail(a, a->fence.issued, NULL, NULL, kick_rc);
            rc = OS32_ERR_IO;
        }
    }
    k_fence = a->fence.issued;
finish:
    if (direct.nheads)
        rc = layer_direct_finish(&direct, rc, k_fence, GFX2_SUBMIT_DL);
    gfx2_work_free(&work);
    gfx2_closing_sweep(a);
out:
    *done = k_done; *fence = k_fence;
    return rc;
}
