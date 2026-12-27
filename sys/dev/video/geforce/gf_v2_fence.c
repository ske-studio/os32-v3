/* HAL v2 to GeForce reference mapping; HAL_V2_DESIGN section 6-3. */
#include "gf_v2.h"

static int gf_v2_fail(struct gf_v2 *g, int rc)
{
    struct gf_v2_ring *r = &g->ring;
    if (r->count)
        g->failed_upto = r->e[(r->head + GF_V2_RING - 1) % GF_V2_RING].v2;
    return rc;
}

int gf_v2_fence_idle(struct gf_v2 *g, u32 dl)
{
    struct gf_v2_ring *r = &g->ring;
    u32 at;
    int rc;
    if (!r->count || !g->ch || g->ch->state != GF2_RUN || g->ch->epoch != g->epoch) return 0;
    at = (r->head + GF_V2_RING - 1) % GF_V2_RING;
    rc = gf2_kick(g->ch);
    if (!rc) rc = gf2_fence_wait(g->ch, r->e[at].f, dl);
    if (rc) return gf_v2_fail(g, rc);
    g->completed = r->e[at].v2;
    r->tail = r->head; r->count = 0;
    return 0;
}

int gf_v2_fence_emit(struct gf_v2 *g, u32 v2, u32 dl)
{
    struct gf_v2_ring *r = &g->ring;
    struct gf2_fence f;
    int rc;
    if (r->count == GF_V2_RING) {
        rc = gf2_kick(g->ch);
        if (!rc) rc = gf2_fence_wait(g->ch, r->e[r->tail].f, dl);
        if (rc) return gf_v2_fail(g, rc);
        g->completed = r->e[r->tail].v2;
        r->tail = (r->tail + 1) % GF_V2_RING;
        r->count--;
    }
    rc = gf2_fence_emit(g->ch, &f, dl);
    if (rc) return gf_v2_fail(g, rc);
    r->e[r->head] = (struct gf_v2_ring_e){v2, f};
    r->head = (r->head + 1) % GF_V2_RING;
    r->count++;
    return 0;
}

int gf_v2_fence_state(struct gf_v2 *g, u32 *completed, u32 *failed_upto)
{
    struct gf_v2_ring *r = &g->ring;
    int rc = 0;
    while (r->count) {
        int done;
        rc = gf2_fence_poll(g->ch, r->e[r->tail].f, &done);
        if (rc || !done) break;
        g->completed = r->e[r->tail].v2;
        r->tail = (r->tail + 1) % GF_V2_RING;
        r->count--;
    }
    *completed = g->completed;
    if (rc) gf_v2_fail(g, rc);
    *failed_upto = g->failed_upto;
    return rc;
}

int gf_v2_fence_wait(struct gf_v2 *g, u32 v2, u32 dl)
{
    struct gf_v2_ring *r = &g->ring;
    if (!v2 || (g->completed && (i32)(g->completed - v2) >= 0)) return 0;
    for (u32 i = 0; i < r->count; i++) {
        u32 at = (r->tail + i) % GF_V2_RING;
        if (r->e[at].v2 == v2) {
            int rc = gf2_kick(g->ch);
            if (!rc) {
                /* RUN already enables all PGRAPH sources. Arm before reading
                 * the reference, without clearing a pending vblank. */
                struct gf_foundation *f = g->ch->f;
                f->notify_wait = f->running && f->wanted_graph;
                rc = gf2_fence_wait(g->ch, r->e[at].f, dl);
                f->notify_wait = false;
            }
            if (rc) return gf_v2_fail(g, rc);
            g->completed = v2;
            r->tail = (at + 1) % GF_V2_RING;
            r->count -= i + 1;
            return 0;
        }
    }
    return 0;
}

void gf_v2_fence_reset(struct gf_v2 *g)
{
    struct gf_v2_ring *r = &g->ring;
    if (r->count) g->failed_upto = r->e[(r->head + GF_V2_RING - 1) % GF_V2_RING].v2;
    *r = (struct gf_v2_ring){0};
}
