#include "gx_internal.h"
#include <string.h>

static int registration(GX *g, u32 a, u32 ag)
{
    int rc = gx_live(g);
    if (rc) return rc;
    return g->a == a && g->ag == ag ? 0 : OS32_ERR_STALE;
}

int gx_wait_saved(GX *g, struct gx_queue *q)
{
    if (!q->fence) return 0;
    int rc = GX_CALL(g, fence_wait, g->a, q->fence, 1000);
    if (!rc) { q->completed = q->fence; q->fence = 0; }
    return rc;
}

int gx_wait_prior(GX *g, u32 a, u32 ag, u32 f)
{
    int rc = registration(g, a, ag);
    if (rc) return rc;
    struct gx_queue *q = g->owner->queue;
    if (q->fence != f) return OS32_ERR_STALE;
    return gx_wait_saved(g, q);
}

static int submit(GX *g, struct gx_queue *q, const GFX2_Op *ops, u32 n, u32 *done)
{
    u32 fence = 0;
    *done = 0;
    int rc = GX_CALL(g, submit, g->a, ops, n, g->ag, done, &fence);
    if (fence) q->fence = fence;
    return rc;
}

int gx_save_fence(GX *g)
{
    u32 done;
    return submit(g, g->owner->queue, NULL, 0, &done);
}

static int retry_one(GX *g, struct gx_queue *q, const GFX2_Op *op)
{
    u32 how, done;
    int rc = gx_wait_saved(g, q);
    if (rc) return rc;
    rc = GX_CALL(g, check_actual, g->a, g->ag, op, &how);
    if (rc) return rc;
    if (how != GFX2_HOW_NOSUPPORT) {
        rc = submit(g, q, op, 1, &done);
        if (rc != OS32_ERR_NOSYS || done) return rc;
        rc = gx_wait_saved(g, q);
        if (rc) return rc;
    }
    return gx_op_fallback(g, op);
}

static int flush_queue(GX *g, struct gx_queue *q)
{
    int rc = 0;
    if (q->count) {
        u32 at = 0;
        while (at < q->count) {
            u32 done, n = q->count - at;
            rc = submit(g, q, q->ops + at, n, &done);
            if (rc != OS32_ERR_NOSYS || done >= n) break;
            /* Only done identifies the prefix. The fence may predate this batch. */
            at += done;
            rc = retry_one(g, q, &q->ops[at]);
            if (rc) break;
            at++;
        }
        q->count = q->bytes = 0;
    }
    return rc;
}

int gx_flush_prior(GX *g, u32 a, u32 ag, u32 *unreaped)
{
    if (!unreaped) return OS32_ERR_INVAL;
    int rc = registration(g, a, ag);
    if (rc) return rc;
    struct gx_queue *q = g->owner->queue;
    rc = flush_queue(g, q);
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
    int rc = gfx2_draw_flush(g);
    return rc ? rc : gx_wait_saved(g, g->owner->queue);
}

int gfx2_draw_finish(GX *g)
{
    int rc = gfx2_draw_flush(g);
    if (!rc) rc = gx_save_fence(g);
    return rc ? rc : gx_sync(g);
}

int gx_enqueue(GX *g, GFX2_Op op, const void *input, u32 bytes)
{
    int rc = gx_live(g);
    if (rc) return rc;
    struct gx_queue *q = g->owner->queue;
    if (bytes > sizeof(q->input) || (bytes && !input)) return OS32_ERR_INVAL;
    if (q->count == GFX2_MAX_CMDS || bytes > sizeof(q->input) - q->bytes) {
        rc = flush_queue(g, q);
        if (rc) return rc;
    }
    if (bytes) {
        op.data = (u32)memcpy(q->input + q->bytes, input, bytes);
        q->bytes += bytes;
    }
    q->ops[q->count++] = op;
    return 0;
}
