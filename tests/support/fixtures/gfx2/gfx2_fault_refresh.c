#include "../fail.h"
#include "gfx2_int.h"
#include "sys/dev/video/geforce/gf_v2.h"

struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
static struct gfx2_adapter adapter;
static struct gf_v2 gpu;
static struct gf2_chan channel;
static unsigned polls, refreshes, waits, stops, fault_refresh;
static int fault_rc, use_ring;

struct gfx2_adapter *gfx2_adapter_get(u32 index) { return index ? NULL : &adapter; }
void gfx2_flip_poll(struct gfx2_adapter *a) {}
void gfx2_closing_sweep(struct gfx2_adapter *a) {}
void gfx2_quarantine_drain(struct gfx2_adapter *a) {}
void gfx_policy_reeval(void) {}
int gfx2_surf_state_set(struct gfx2_surf *s, u32 state) { s->state = state; return 0; }
int gf2_fence_poll(struct gf2_chan *ch, struct gf2_fence f, int *done)
{
    polls++;
    *done = f.seq == 1;
    return *done ? 0 : GF2_EFAULT;
}

static int state(void *ctx, u32 *completed, u32 *failed)
{
    refreshes++;
    if (use_ring) return gf_v2_fence_state(&gpu, completed, failed) ? OS32_ERR_IO : 0;
    *completed = 1;
    *failed = refreshes == fault_refresh ? 2 : 0;
    return *failed ? fault_rc : 0;
}

static int wait(void *ctx, u32 f, u32 dl) { waits++; return 0; }
static int stop(void *ctx) { stops++; return 0; }
static const GfxBackendV2 backend = {.fence_state = state, .fence_wait = wait, .stop = stop};

static void setup(u32 issued)
{
    adapter = (struct gfx2_adapter){.be = &backend, .fence.issued = issued};
    refreshes = waits = stops = 0;
    gfx2_surfs[0] = (struct gfx2_surf){.state = GFX2_ST_IDLE, .last_write = 1};
    gfx2_surfs[1] = (struct gfx2_surf){.state = GFX2_ST_IDLE, .last_write = 2};
}

static int test(void)
{
    u32 completed, failed;
    setup(2);
    gpu.ch = &channel;
    gpu.ring.count = gpu.ring.head = 2;
    for (u32 i = 0; i < 2; ++i) {
        gpu.ring.e[i].v2 = i + 1;
        gpu.ring.e[i].f.seq = i + 1;
    }
    use_ring = 1;
    if (gfx2_fence_query(0, &completed, &failed) != OS32_ERR_IO || polls != 2 ||
        gfx2_surfs[0].state != GFX2_ST_IDLE || gfx2_surfs[1].state != GFX2_ST_LOST ||
        stops != 1 || adapter.state != GFX2_AD_LOST) FAIL("GeForce partial completion lost");
    use_ring = 0;
    gfx2_adapter_recovered(&adapter);
    if (gfx2_fence_wait(0, 1, 1) || gfx2_fence_wait(0, 2, 1) != OS32_ERR_STALE ||
        gfx2_fence_query(0, &completed, &failed) || completed != 1 || failed != 2) FAIL("failure lower bound lost");
    for (int q = 0; q < 3; q++) {
        setup(3);
        fault_refresh = q == 1 ? 2 : 1;
        fault_rc = 0;
        int rc = q == 2 ? gfx2_fence_query(0, &completed, &failed) : gfx2_fence_wait(0, 3, 1);
        if (rc != OS32_ERR_IO || refreshes != fault_refresh || waits != (q == 1) ||
            gfx2_fence_query(0, &completed, &failed) || completed != 1 || failed != 2) FAIL("new failure outside requested fence");
        gfx2_adapter_recovered(&adapter);
        fault_refresh = refreshes + 1;
        fault_rc = OS32_ERR_IO;
        if (gfx2_fence_wait(0, 2, 1) != OS32_ERR_STALE || refreshes != fault_refresh - 1 ||
            gfx2_fence_wait(0, 3, 1) != OS32_ERR_IO || refreshes != fault_refresh) FAIL("known failure refreshed");
    }
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(test()));
    __builtin_unreachable();
}
