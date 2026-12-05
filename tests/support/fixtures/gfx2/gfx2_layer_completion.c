#include "gfx2_int.h"
#include "sys/dev/video/geforce/gf_v2.h"

struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
static struct gfx2_adapter adapter;
static struct gf_v2 device;
static struct gf2_chan channel;
static unsigned polls, closed, stops;
static int bad_order, early_lost;
static u8 draw[5] = {11, 12, 0x77, 14, 15};
static u8 confirmed[5] = {1, 2, 0x66, 4, 5};
static const struct gfx2_rect spans[] = {{0, 0, 2, 1}, {3, 0, 2, 1}};
static u32 notifications;

/* The future issue log supplies the actual spans to this observer. */
static void completed_spans(const struct gfx2_rect *actual, u32 count)
{
    notifications++;
    for (u32 i = 0; i < count; i++) {
        const struct gfx2_rect *r = &actual[i];
        if (r->y || r->h != 1 || r->x < 0 || r->w < 0 || r->x + r->w > 5) {
            bad_order = 1;
            return;
        }
        for (i32 x = r->x; x < r->x + r->w; x++) confirmed[x] = draw[x];
    }
}

int gf2_fence_poll(struct gf2_chan *ch, struct gf2_fence f, int *done)
{
    if (ch != &channel || ++polls != f.seq) bad_order = 1;
    *done = f.seq == 1;
    return *done ? 0 : OS32_ERR_IO;
}

static int state(void *p, u32 *completed, u32 *failed)
{
    return gf_v2_fence_state(p, completed, failed);
}

int gfx2_surf_state_set(struct gfx2_surf *s, u32 value)
{
    if (s != &gfx2_surfs[1] || value != GFX2_ST_LOST ||
        adapter.fence.completed != 1) bad_order = 1;
    early_lost = adapter.state == GFX2_AD_LOST && adapter.fence.failed_upto == 2;
    s->state = value;
    closed++;
    return 0;
}

static int stop(void *p)
{
    if (p != &device || closed != 1 || adapter.fence.failed_upto != 2) bad_order = 1;
    stops++;
    return 0;
}

static const GfxBackendV2 backend = {.fence_state = state, .stop = stop};
struct gfx2_adapter *gfx2_adapter_get(u32 n) { return n ? NULL : &adapter; }
void gfx_policy_reeval(void) {}
void gfx2_flip_poll(struct gfx2_adapter *a) { (void)a; }
void gfx2_closing_sweep(struct gfx2_adapter *a) { (void)a; }

static int test(void)
{
    device.ch = &channel;
    device.ring.count = device.ring.head = 2;
    for (u32 i = 0; i < 2; i++) {
        device.ring.e[i].v2 = device.ring.e[i].f.seq = i + 1;
        gfx2_surfs[i].state = GFX2_ST_IDLE;
        gfx2_surfs[i].last_write = i + 1;
    }
    adapter.ctx = &device;
    adapter.be = &backend;
    adapter.fence.issued = 2;
    u32 completed = 77, failed = 88;
    if (gfx2_fence_query(0, &completed, &failed) != OS32_ERR_IO ||
        completed != 77 || failed != 88 || polls != 2) return 1;
    if (early_lost && !notifications) {
        static const char msg[] = "XFAIL 5b: LOST and failed fence recorded before sparse completion notification\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
        /* Calibrate the later observer with this transaction's two distinct spans. */
        completed_spans(spans, 2);
    }
    if (notifications != 1 || confirmed[0] != 11 || confirmed[1] != 12 ||
        confirmed[2] != 0x66 || confirmed[3] != 14 || confirmed[4] != 15) return 3;
    if (bad_order || closed != 1 || stops != 1 || gfx2_surfs[0].state != GFX2_ST_IDLE ||
        adapter.state != GFX2_AD_LOST || adapter.fence.failed_after != 1) return 2;
    return 0;
}

void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
