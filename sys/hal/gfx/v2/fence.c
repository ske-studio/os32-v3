/* HAL v2 fence and CPU synchronization. */
#include "layer_private.h"
#include "gfx2_int.h"
#include "arch_cpu.h"
#include "gfx_policy.h"

#define GFX2_EMIT_DL 1000000u
#define GFX2_SWEEP_STEP 0x40000000UL

static int reached(u32 completed, u32 f)
{
    return !f || (i32)(completed - f) >= 0;
}

static void sweep(struct gfx2_adapter *a)
{
    u32 i;
    for (i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->state == GFX2_ST_FREE || s->adapter != a->index) continue;
        if (reached(a->fence.completed, s->last_write)) s->last_write = 0;
        if (reached(a->fence.completed, s->last_read)) s->last_read = 0;
    }
}

void gfx2_adapter_lost(struct gfx2_adapter *a, int held)
{
    u32 i;
    if (overlay_trace.stage) {
        serial_puts_polled("LOST ");
        overlay_error(overlay_trace.stage, overlay_trace.rc);
        overlay_trace = (struct overlay_trace){0};
    }
    if (a->state != GFX2_AD_OK) {
        if (held) a->state = GFX2_AD_LOST_HELD;
        return;
    }
    a->state = GFX2_AD_LOST;
    a->gen++;
    gfx2_layer_lost(a);
    for (i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->state != GFX2_ST_FREE && s->adapter == a->index && s->last_write &&
            !reached(a->fence.completed, s->last_write) &&
            reached(a->fence.failed_upto, s->last_write))
            (void)gfx2_surf_state_set(s, GFX2_ST_LOST);
    }
    if (held || a->be->stop(a->ctx)) a->state = GFX2_AD_LOST_HELD;
    gfx_policy_reeval();
}

void gfx2_adapter_recovered(struct gfx2_adapter *a)
{
    a->state = GFX2_AD_OK;
    gfx2_quarantine_drain(a);
}

static void record_failure(struct gfx2_adapter *a, u32 failed)
{
    if (failed && (!a->fence.failed_upto || !reached(a->fence.failed_upto, failed))) {
        a->fence.prev_failed_after = a->fence.failed_after;
        a->fence.prev_failed_upto = a->fence.failed_upto;
        a->fence.failed_after = a->fence.completed;
        a->fence.failed_upto = failed;
    }
    gfx2_adapter_lost(a, 0);
}

static int read_fences(struct gfx2_adapter *a)
{
    u32 completed = a->fence.completed, failed = 0;
    int rc;
    rc = a->be->fence_state(a->ctx, &completed, &failed);
    a->fence.completed = completed;
    if (rc) {
        record_failure(a, a->fence.issued);
        return rc;
    }
    if (failed && (!a->fence.failed_upto || !reached(a->fence.failed_upto, failed))) {
        record_failure(a, failed);
        return OS32_ERR_IO;
    }
    return 0;
}

static int refresh(struct gfx2_adapter *a)
{
    return a->state == GFX2_AD_OK ? read_fences(a) : OS32_ERR_STALE;
}

void gfx2_fence_drain_stopped(struct gfx2_adapter *a)
{
    /* stop can finish queued work after the adapter has already gone LOST. */
    if (!gfx2_fence_done(a, a->fence.issued)) (void)read_fences(a);
    gfx2_quarantine_drain(a);
}

u32 gfx2_fence_reserve(struct gfx2_adapter *a)
{
    u32 f;
    if (a->state != GFX2_AD_OK) return 0;
    if (a->fence.reserved) return a->fence.reserved;
    f = a->fence.issued;
    if (a->fence.failed_upto && (i32)(a->fence.failed_upto - f) > 0)
        f = a->fence.failed_upto;
    f++;
    if (!f) f = 1;
    a->fence.reserved = f;
    return f;
}

static void note(struct gfx2_surf *dst, struct gfx2_surf *src, u32 f)
{
    if (dst) dst->last_write = f;
    if (src) src->last_read = f;
}

void gfx2_fence_commit_fail(struct gfx2_adapter *a, u32 f, struct gfx2_surf *dst, struct gfx2_surf *src, int rc)
{
    (void)rc;
    note(dst, src, f);
    a->fence.reserved = 0;
    record_failure(a, f);
}

int gfx2_fence_commit(struct gfx2_adapter *a, u32 f, struct gfx2_surf *dst, struct gfx2_surf *src)
{
    int rc = a->be->fence_emit(a->ctx, f, GFX2_EMIT_DL);
    note(dst, src, f);
    a->fence.reserved = 0;
    if (rc) { gfx2_fence_commit_fail(a, f, NULL, NULL, rc); return rc; }
    a->fence.issued = f;
    if ((f / GFX2_SWEEP_STEP) != (a->fence.last_sweep / GFX2_SWEEP_STEP)) {
        rc = refresh(a);
        sweep(a);
        a->fence.last_sweep = f;
        if (rc) return rc;
    }
    return 0;
}

void gfx2_fence_abandon(struct gfx2_adapter *a, u32 f)
{
    if (a->fence.reserved == f) a->fence.reserved = 0;
}

int gfx2_fence_done(struct gfx2_adapter *a, u32 f)
{
    return reached(a->fence.completed, f) ||
        (a->fence.failed_upto && reached(a->fence.failed_upto, f));
}

static int in_failure_interval(u32 after, u32 upto, u32 f)
{
    return upto && reached(upto, f) && (!after || !reached(after, f));
}

static int failed_fence(const struct gfx2_adapter *a, u32 f)
{
    /* Failure completion remains STALE when recovery advances completed. */
    if (in_failure_interval(a->fence.failed_after, a->fence.failed_upto, f)) return 1;
    return in_failure_interval(a->fence.prev_failed_after, a->fence.prev_failed_upto, f);
}

int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl_us)
{
    int rc;
    if (!f) return 0;
    if (failed_fence(a, f)) return OS32_ERR_STALE;
    if (a->state == GFX2_AD_OK) {
        rc = refresh(a);
        if (rc) return rc;
    }
    if (reached(a->fence.completed, f)) return 0;
    if (a->state != GFX2_AD_OK) return OS32_ERR_STALE;
    rc = a->be->fence_wait(a->ctx, f, dl_us);
    if (rc) { record_failure(a, a->fence.issued); return rc; }
    return refresh(a);
}

static void gart_flush(const struct gfx2_surf *s, int to_device)
{
    const u32 *pfns;
    u32 n;
    if (gfx2_gart_pfns(s, &pfns, &n)) return;
    for (u32 i = 0; i < n; i++)
        arch_dma_flush(P2V(pfns[i] * MEM_PAGE_SIZE), MEM_PAGE_SIZE, to_device);
}

int gfx2_cpu_begin(struct gfx2_surf *s, u32 access, u32 dl_us)
{
    if (s->raw) return OS32_ERR_NOSYS;
    struct gfx2_adapter *a = gfx2_adapter_get(s->adapter);
    int rc;
    if (s->state == GFX2_ST_LOST) return OS32_ERR_STALE;
    rc = gfx2_fence_wait_k(a, s->last_write, dl_us);
    if (!rc && (access & GFX2_CPU_W)) rc = gfx2_fence_wait_k(a, s->last_read, dl_us);
    if (rc) return rc;
    if (s->pool == GFX2_POOL_GART) gart_flush(s, 0); /* 一部だけ書く時も、隣の古い cache 行を戻さない */
    if (gfx2_fence_done(a, s->last_write)) s->last_write = 0;
    if (gfx2_fence_done(a, s->last_read)) s->last_read = 0;
    return 0;
}

int gfx2_surf_quiesce(struct gfx2_surf *s, u32 dl_us)
{
    struct gfx2_adapter *a = gfx2_adapter_get(s->adapter);
    int rc = gfx2_fence_wait_k(a, s->last_write, dl_us);
    if (!rc) rc = gfx2_fence_wait_k(a, s->last_read, dl_us);
    return rc;
}

void gfx2_cpu_end(struct gfx2_surf *s, u32 access, const struct gfx2_rect *r)
{
    GfxSyncCtx *ctx;
    u32 mode;
    if (!(access & GFX2_CPU_W)) return;
    if (s->pool == GFX2_POOL_GART) gart_flush(s, 1);
    if ((s->flags & GFX2_SF_ALIAS) && !gfx2_sync_get(gfx2_adapter_get(s->adapter), s->head, &ctx, &mode)) {
        if (mode == GFXSYNC_DIRECT) { (void)gfxsync_flush(ctx); return; }
        if (mode == GFXSYNC_SHADOW) { gfx2_dirty_add(s, r); return; }
    }
    if (s->pool == GFX2_POOL_VRAM) arch_cpu_serialize();
}

int gfx2_fence_wait(u32 adapter, u32 f, u32 deadline_ms)
{
    struct gfx2_adapter *a = gfx2_adapter_get(adapter);
    u32 dl = deadline_ms > U32_MAX / 1000u ? U32_MAX : deadline_ms * 1000u;
    if (!a) return OS32_ERR_INVAL;
    return gfx2_fence_wait_k(a, f, dl);
}

int gfx2_fence_query(u32 adapter, u32 *completed, u32 *failed_upto)
{
    struct gfx2_adapter *a = gfx2_adapter_get(adapter);
    int rc = 0;
    if (!a || !completed || !failed_upto) return OS32_ERR_INVAL;
    gfx2_flip_poll(a);
    if (a->state == GFX2_AD_OK) rc = refresh(a);
    if (rc) return rc;
    sweep(a);
    gfx2_closing_sweep(a);
    *completed = a->fence.completed;
    *failed_upto = a->fence.failed_upto;
    return 0;
}

static void note_refs(u32 f, const struct gfx2_ext_ref *ref, u32 n)
{
    for (u32 i = 0; i < n; i++)
        note((ref[i].access & GFX2_CPU_W) ? ref[i].s : NULL,
             (ref[i].access & GFX2_CPU_R) ? ref[i].s : NULL, f);
}

int gfx2_fence_commit_refs(struct gfx2_adapter *a, u32 f, const struct gfx2_ext_ref *ref, u32 n)
{
    note_refs(f, ref, n);
    return gfx2_fence_commit(a, f, NULL, NULL);
}

void gfx2_fence_commit_fail_refs(struct gfx2_adapter *a, u32 f, const struct gfx2_ext_ref *ref,
                                 u32 n, int rc)
{
    note_refs(f, ref, n);
    gfx2_fence_commit_fail(a, f, NULL, NULL, rc);
}
