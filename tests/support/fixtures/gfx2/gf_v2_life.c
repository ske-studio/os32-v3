#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/display/api.h"
static struct gf_v2 g;
static struct gf2_chan ch;
static struct gf_foundation foundation;
static struct gf3_ctx accel;
static struct gf4_ctx display;
static struct gf4_test_ops ops;
static const struct gf4_test_ops *slot = &ops;
static GeforceModuleContext context;
const GeforceModuleContext *geforce_context = &context;
static int seq, ranges, garts, failures, wait_rc, off, waits;
static int clock_now(void *opaque, u32 *out) { (void)opaque; *out = 42; return 0; }
int gf2_kick(struct gf2_chan *c) { (void)c; return 0; }
int gf2_fence_poll(struct gf2_chan *c, struct gf2_fence f, int *done)
{ (void)c; (void)f; *done = 1; return 0; }
int gf2_fault_check(struct gf2_chan *c) { (void)c; return 0; }
int gf2_fence_emit(struct gf2_chan *c, struct gf2_fence *f, u32 dl) { (void)c; (void)f; (void)dl; return 0; }
int gf2_fence_wait(struct gf2_chan *c, struct gf2_fence f, u32 dl) { (void)c; (void)f; (void)dl; waits++; return wait_rc; }
int gf_v2_gart_range(void *a, u32 b, u32 c, u32 d) { (void)a; (void)b; (void)c; (void)d; return 0; }
void gf3_range_query_set(struct gf3_ctx *c, gf3_range_fn fn, void *a) { (void)c; (void)fn; (void)a; ranges = ++seq; }
int gf_v2_gart_start(struct gf_v2 *a, u32 dl) { (void)a; (void)dl; garts = ++seq; return 0; }
static i32 failed(void *owner, i32 rc, u32 dl) { (void)owner; (void)rc; (void)dl; failures++; if (off) ch.state = GF2_OFF; return 0; }
#ifdef GFX2_TEST_EPOCH_FAILURE
struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
int gfx2_surf_state_set(struct gfx2_surf *s, u32 state) { s->state = state; return 0; }
void gfx_policy_reeval(void) {}
static int epoch_fence_state(void *ctx, u32 *done, u32 *failed)
{
    return gf_v2_rc(gf_v2_fence_state(ctx, done, failed));
}
static int epoch_stop(void *ctx) { (void)ctx; return 0; }
static int epoch_failure(void)
{
    const GfxBackendV2 be = {.fence_state=epoch_fence_state, .stop=epoch_stop};
    struct gfx2_adapter a = {.be=&be, .ctx=&g, .fence={.issued=7, .completed=6}};
    return gfx2_fence_wait_k(&a, 7, 1) == OS32_ERR_IO &&
        gfx2_fence_wait_k(&a, 7, 1) == OS32_ERR_STALE &&
        gfx2_fence_wait_k(&a, 6, 1) == 0 && a.fence.failed_upto == 7;
}
#endif
static int test(void)
{
    static const struct gf4_links links = { .failed = failed };
    context.display_out = &slot; ops.ctx = &display; display.ch = &ch; display.accel = &accel;
    display.ready = display.accepting = 1; display.links = &links;
    ch.f = &foundation; ch.state = GF2_RUN; ch.epoch = 2; accel.ready = 1; accel.epoch = 2;
    foundation.io.timing.clock_us = clock_now;
    u32 deadline;
    if (gf_v2_deadline(&ch, 100, &deadline) || deadline != 142) return 9;
    g.epoch = 1; g.completed = 6; g.ring.count = 1; g.ring.head = 1; g.ring.e[0].v2 = 7;
    if (gf_v2_start(&g, 100) || g.lost || g.ring.count || g.failed_upto != 7 || ranges != 1 || garts != 2) return 1;
    #ifdef GFX2_TEST_EPOCH_FAILURE
    if (!epoch_failure()) return 20;
#endif
    g.failed_upto = 0;
    g.ring.head = 3; g.ring.tail = 0; g.ring.count = 3;
    g.ring.e[0].v2 = 8; g.ring.e[1].v2 = 9; g.ring.e[2].v2 = 10;
    if (gf_v2_fence_idle(&g, 100) || g.ring.count || g.ring.tail != g.ring.head ||
        g.completed != 10 || g.failed_upto || waits != 1) return 10;
    ch.epoch++; accel.epoch++;
    if (gf_v2_start(&g, 100) || g.failed_upto || g.ring.count) return 11;
    if (gf_v2_fence_idle(&g, 100) || waits != 1) return 12;
    g.ring.count = 1; g.ring.head = 4; g.ring.e[3].v2 = 11;
    ch.epoch++;
    if (gf_v2_fence_idle(&g, 100) || waits != 1) return 13;
    ch.epoch--;
    wait_rc = GF2_ETIME;
    if (gf_v2_fence_idle(&g, 100) != GF2_ETIME || g.failed_upto != 11 || waits != 2) return 14;
    wait_rc = 0; g.failed_upto = 0;
    if (gf_v2_stop(&g)) return 15;
    if (g.ring.count || g.completed != 11) return 16;
    accel.ready = 0; garts = 0;
    if (gf_v2_start(&g, 100) != GF3_ESTATE || !g.lost || garts) return 2;
    if (gf_v2_stop(&g) || !g.lost || failures) return 3;
    wait_rc = GF2_ETIME;
    if (gf_v2_stop(&g) != OS32_ERR_IO || failures != 1) return 4;
    off = 1;
    if (gf_v2_stop(&g) || failures != 2 || ch.state != GF2_OFF) return 5;
    if (gf_v2_stop(&g) || failures != 2) return 6;
    ch.state = GF2_RUN; ch.epoch++;
    if (gf_v2_stop(&g) || failures != 2) return 7;
    if (gf_v2_rc(GF2_ETIME) != OS32_ERR_TIMEOUT || gf_v2_rc(GF3_EBUSY) != OS32_ERR_BUSY) return 8;
    accel.ready = 1; accel.epoch = ch.epoch;
    if (gf_v2_start(&g, 100)) return 16;
    g.failed_upto = 0;
    g.ring.head = 3; g.ring.tail = 0; g.ring.count = 3;
    for (u32 i = 0; i < 3; i++) g.ring.e[i].v2 = 20 + i;
    wait_rc = 0;
    if (gf_v2_stop(&g) || g.ring.count || g.completed != 22) return 16;
    ch.epoch++; accel.epoch++;
    if (gf_v2_start(&g, 100) || g.failed_upto) return 16;
    return 0;
}
void _start(void) { int rc = test(); __asm__ volatile("int $0x80" : : "a"(1), "b"(rc)); __builtin_unreachable(); }
