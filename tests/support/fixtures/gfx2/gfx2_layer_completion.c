#include "gfx2_int.h"
#include "sys/dev/video/geforce/gf_v2.h"
#include "expected_red.h"

static struct gfx2_adapter adapter;
static struct gf_v2 device;
static struct gf2_chan channel;
static unsigned marks, polls, closed, stops, policies, notifications;
static int bad_order;
static u8 draw[5] = {11, 12, 0x77, 14, 15};
static u8 confirmed[5] = {1, 2, 0x66, 4, 5};

/* 5b: seed f1 with [0,2) and [3,5) in the real issue log and observe the
 * completion callback before closure. The confirmed hole must stay 0x66. */
int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *f, u32 dl)
{
    if (ch != &channel || dl != 1000000) return OS32_ERR_IO;
    *f = (struct gf2_fence){.seq = ++marks};
    return 0;
}

int gf2_kick(struct gf2_chan *ch) { return OS32_ERR_IO; }
int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence f, u32 dl) { return OS32_ERR_IO; }

int gf2_fence_poll(struct gf2_chan *ch, struct gf2_fence f, int *done)
{
    if (ch != &channel || ++polls != f.seq || closed || stops) bad_order = 1;
    *done = f.seq == 1;
    return *done ? 0 : OS32_ERR_IO;
}

static int mark(void *p, u32 f, u32 dl) { return gf_v2_fence_emit(p, f, dl); }
static int state(void *p, u32 *completed, u32 *failed)
{
    return gf_v2_fence_state(p, completed, failed);
}

void __real_gfx2_dirty_add(struct gfx2_surf *s, const struct gfx2_rect *r);
void __wrap_gfx2_dirty_add(struct gfx2_surf *s, const struct gfx2_rect *r)
{
    notifications++;
    __real_gfx2_dirty_add(s, r);
}

int __real_gfx2_surf_state_set(struct gfx2_surf *s, u32 value);
int __wrap_gfx2_surf_state_set(struct gfx2_surf *s, u32 value)
{
    /* At the current closure edge the failure and LOST are already public. */
    if (s != &gfx2_surfs[1] || value != GFX2_ST_LOST || polls != 2 ||
        adapter.fence.completed != 1 || adapter.fence.failed_after != 1 ||
        adapter.fence.failed_upto != 2 || adapter.state != GFX2_AD_LOST ||
        stops || notifications || confirmed[0] != 1 || confirmed[1] != 2 || confirmed[2] != 0x66 ||
        confirmed[3] != 4 || confirmed[4] != 5) bad_order = 1;
    closed++;
    return __real_gfx2_surf_state_set(s, value);
}

static int stop(void *p)
{
    if (p != &device || closed != 1 || policies) bad_order = 1;
    stops++;
    return 0;
}

static const GfxBackendV2 backend = {.fence_emit = mark, .fence_state = state, .stop = stop};
struct gfx2_adapter *gfx2_adapter_get(u32 n) { return n ? NULL : &adapter; }
void gfx_policy_reeval(void) { if (stops != 1) bad_order = 1; policies++; }
void gfx2_flip_poll(struct gfx2_adapter *a) { (void)a; }
void __wrap_gfx2_closing_sweep(struct gfx2_adapter *a) { (void)a; }

static int test(void)
{
    device.ch = &channel;
    adapter.ctx = &device;
    adapter.be = &backend;
    gfx2_surfs[0].kva = draw;
    gfx2_surfs[0].w = sizeof(draw);
    gfx2_surfs[0].h = 1;
    for (u32 i = 0; i < 2; i++) {
        gfx2_surfs[i].state = GFX2_ST_IDLE;
        u32 f = gfx2_fence_reserve(&adapter);
        if (f != i + 1 || gfx2_fence_commit(&adapter, f, &gfx2_surfs[i], NULL)) return 1;
    }
    u32 completed = 77, failed = 88;
    if (gfx2_fence_query(0, &completed, &failed) != OS32_ERR_IO ||
        completed != 77 || failed != 88 || marks != 2 || polls != 2 ||
        device.completed != 1 || device.failed_upto != 2 || device.ring.count != 1) return 1;
    if (bad_order || closed != 1 || stops != 1 || policies != 1 ||
        notifications || gfx2_surfs[0].dirty.w ||
        gfx2_surfs[0].state != GFX2_ST_IDLE || gfx2_surfs[1].state != GFX2_ST_LOST ||
        adapter.state != GFX2_AD_LOST || adapter.fence.failed_after != 1) return 2;
    EXPECTED_RED("5b: no sparse completion notification before scan closure and failure record");
    return 0;
}

void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
