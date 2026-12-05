#include "gx_internal.h"
#include <string.h>

static int registration(GX *g, u32 a, u32 ag)
{
    u32 current;
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->a != a || g->ag != ag ||
        GX_CALL(g, adapter_gen, a, &current) || current != ag) return OS32_ERR_STALE;
    return 0;
}

int gx_wait_prior(GX *g, u32 a, u32 ag, u32 f)
{
    int rc = registration(g, a, ag);
    if (rc) return rc;
    struct gx_queue *q = g->owner->queue;
    if (q->fence != f) return OS32_ERR_STALE;
    if (f) {
        rc = GX_CALL(g, fence_wait, a, f, 1000);
        if (rc == OS32_ERR_STALE) {
            u32 completed, failed;
            if (registration(g, a, ag)) return OS32_ERR_STALE;
            rc = GX_CALL(g, fence_query, a, &completed, &failed);
            if (rc) return rc;
            if (registration(g, a, ag)) return OS32_ERR_STALE;
            return failed >= f ? OS32_ERR_IO : OS32_ERR_STALE;
        }
        if (rc) return rc;
    }
    rc = registration(g, a, ag);
    if (!rc) q->fence = 0;
    return rc;
}

int gx_flush_prior(GX *g, u32 a, u32 ag, u32 *unreaped)
{
    if (!unreaped) return OS32_ERR_INVAL;
    int rc = registration(g, a, ag);
    if (rc) return rc;
    struct gx_queue *q = g->owner->queue;
    if (q->count) {
        u32 at = 0;
        while (at < q->count) {
            u32 done = 0, fence = 0, n = q->count - at;
            rc = GX_CALL(g, submit, a, q->ops + at, n, ag, &done, &fence);
            if (fence) q->fence = fence;
            if (rc != OS32_ERR_NOSYS || done >= n || (!done && fence)) break;
            if (done && fence) q->fence = 0;
            at += done;
            u32 how = 0;
            rc = registration(g, a, ag);
            if (!rc) rc = GX_CALL(g, check_actual, a, ag, &q->ops[at], &how);
            if (rc) break;
            if (how == GFX2_HOW_NOSUPPORT) {
                rc = OS32_ERR_NOSYS; /* D3 adds the pixel fallback. */
                break;
            }
            rc = gx_wait_prior(g, a, ag, q->fence);
            if (rc) break;
            done = fence = 0;
            rc = GX_CALL(g, submit, a, &q->ops[at], 1, ag, &done, &fence);
            if (fence) q->fence = fence;
            if (rc) break;
            at++;
        }
        if (rc == OS32_ERR_IO && !registration(g, a, ag)) {
            u32 completed, failed;
            GX_CALL(g, fence_query, a, &completed, &failed);
        }
        q->count = q->bytes = 0;
    }
    *unreaped = q->fence;
    return rc;
}

int gfx2_draw_flush(GX *g)
{
    u32 f;
    return g ? gx_flush_prior(g, g->a, g->ag, &f) : OS32_ERR_INVAL;
}

int gx_sync(GX *g)
{
    u32 f;
    int rc = gx_flush_prior(g, g->a, g->ag, &f);
    return rc ? rc : gx_wait_prior(g, g->a, g->ag, f);
}

int gx_enqueue(GX *g, GFX2_Op op, const void *input, u32 bytes)
{
    int rc = registration(g, g->a, g->ag);
    if (rc) return rc;
    struct gx_queue *q = g->owner->queue;
    if (bytes > sizeof(q->input) || (bytes && !input)) return OS32_ERR_INVAL;
    if (q->count == GFX2_MAX_CMDS || bytes > sizeof(q->input) - q->bytes) {
        rc = gfx2_draw_flush(g);
        if (rc) return rc;
    }
    if (bytes) {
        op.data = (u32)memcpy(q->input + q->bytes, input, bytes);
        q->bytes += bytes;
    }
    q->ops[q->count++] = op;
    return 0;
}
