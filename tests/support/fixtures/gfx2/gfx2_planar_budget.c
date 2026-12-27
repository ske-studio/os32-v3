#define GFX2_REAL_BIND
#define GFX2_REAL_FENCE
#include "../fail.h"
#include "mode_endpoint.h"
#include "expected_red.h"
#include "display_provider.h"
#include "sys/kern/mm/pgalloc.h"
#include "pc98.h"
#include "gfx_internal.h"

struct ledger_surface *ledger_surface_find(u32 backend, u32 role) { return NULL; }

enum { STATUS = 256, SCROLL = 512 };
static u32 trace[32], events, reads;
static int bad_port;

static void record(u32 value)
{
    if (events < sizeof(trace) / sizeof(trace[0])) trace[events] = value;
    ++events;
}

static void capture_out(u32 port, u32 value)
{
    if (port == GDC_GFX_CMD && value == GDC_CMD_SCROLL) record(SCROLL);
    else if (port == GDC_GFX_PARAM) record(value);
    else bad_port = 1;
}

static u32 capture_in(u32 port)
{
    if (port != GDC_GFX_STAT) bad_port = 1;
    /* Return non-full throughout; only alternating samples are empty. */
    const u32 samples[] = {GDC_STAT_VSYNC, 0, GDC_STAT_VSYNC | GDC_STAT_FEMP};
    u32 status = reads < sizeof(samples) / sizeof(samples[0]) ? samples[reads] : GDC_STAT_VSYNC;
    ++reads;
    record(STATUS + status);
    return status;
}

#undef _out
#undef _in
#define _out(port, val) capture_out(port, val)
#define _in(port) capture_in(port)
#include "sys/platform/pc98/gfx_scroll.c"
int gfx2_gart_pfns(const struct gfx2_surf *s, const u32 **out, u32 *n) { __builtin_trap(); }

static int scroll_trial(void)
{
    display_scroll(1, 200, 0, 0);
    const u32 legacy[] = {SCROLL, STATUS + GDC_STAT_VSYNC, STATUS,
                          STATUS + GDC_STAT_VSYNC + GDC_STAT_FEMP,
                          40, 0, 0xe0, 24, 0, 0, 32, 0};
    if (bad_port || events != sizeof(legacy) / sizeof(legacy[0])) FAIL("scroll port order");
    for (u32 i = 0; i < events; ++i)
        if (trace[i] != legacy[i]) FAIL("scroll port order (trace)");
    EXPECTED_RED("K1a scroll order: product OUT SCROLL precedes retrace IN");
    EXPECTED_RED("K1a scroll FIFO: product makes no status IN between PRAM bytes or after byte 8");
    return 0;
}

int planar_apply_palette(void *provider, u32 first, u32 count, const u32 *rgb) { return 0; }
GfxBackend gfx_backend_pc98, gfx_backend_pegc, gfx_backend_cirrus;
GfxBackend gfx_backend_geforce, gfx_backend_trident;
void kprintf(u8 attr, const char *fmt, ...) { __builtin_trap(); }
int pc98_start_selected_mode(int mode, u8 *const planes[], u32 bytes) { return 0; }

void gfx2_quarantine_drain(struct gfx2_adapter *a) {}
/* The linked bind entries are never reached: no head owns a DRAW binding. */
void *kzalloc(u32 bytes) { __builtin_trap(); }
void kfree(void *p) { __builtin_trap(); }
void *kmemset(void *dst, int value, u32 n) { __builtin_trap(); }
void gfx_policy_reeval(void) {}

static u32 now, completed, waits, fences[2], budgets[2], stops, stop_at;
static int fail_writer;

static int fence_state(void *ctx, u32 *done, u32 *failed)
{
    *done = completed;
    *failed = 0;
    return 0;
}

static int fence_wait(void *ctx, u32 fence, u32 budget)
{
    if (waits >= 2) return OS32_ERR_INVAL;
    fences[waits] = fence;
    budgets[waits++] = budget;
    if (fail_writer) {
        now += 90000;
        return OS32_ERR_IO;
    }
    u32 work = fence == 1 ? 90000 : 10001;
    now += work < budget ? work : budget;
    if (work > budget) return OS32_ERR_TIMEOUT;
    completed = fence;
    return 0;
}

static int legacy_stop(void *ctx)
{
    ++stops;
    stop_at = now;
    now += 110000;
    return OS32_ERR_TIMEOUT;
}

static int budget_trial(int fault)
{
    const u32 start = 1500;
    now = start;
    completed = waits = stops = stop_at = issues = publications = 0;
    adapter.head[0].mode_id = adapter.head[0].conn_mask = 0;
    fail_writer = fault;
    adapter.state = GFX2_AD_OK;
    adapter.fence = (struct gfx2_fence_st){.issued = 2};
    gfx2_surfs[NEXT_SCAN].last_write = 1;
    gfx2_surfs[NEXT_SCAN].last_read = 2;
    int rc = gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN);
    if (fences[0] != 1 || budgets[0] != 1000000) FAIL("fence wait arguments (first fence)");
    if (fault) {
        if (rc != OS32_ERR_IO || waits != 1 || issues || publications ||
            stops != 1 || stop_at != start + 90000 || now != start + 200000 ||
            adapter.state != GFX2_AD_LOST_HELD) FAIL("stop callbacks");
        EXPECTED_RED("K1c stop: fence failure invokes deadline-less stop once");
    } else {
        if (rc || waits != 2 || fences[1] != 2 || budgets[1] != 1000000 ||
            now != start + 100001 || issues != 1 || publications != 1 || stops) FAIL("fence wait arguments");
        EXPECTED_RED("K1c fence: mode_set passes 1s to both waits and issues after 100ms");
    }
    return 0;
}

static int trial(void)
{
    init_scans();
    /* A fixed scan head selects modes with its DISPLAY alias. */
    gfx2_surfs[NEXT_SCAN].flags = GFX2_SF_ALIAS;
    gfx2_surfs[NEXT_SCAN].role = GFX2_ROLE_DISPLAY;
    int rc = scroll_trial();
    if (rc) return rc;
    adapter.provider = display_provider_by_kind(LEDGER_SF_PC98);
    if (!adapter.provider || adapter.provider->v1 != &gfx_backend_pc98) FAIL("stop callbacks (provider)");
    endpoint.fence_state = fence_state;
    endpoint.fence_wait = fence_wait;
    endpoint.stop = legacy_stop;
    rc = budget_trial(0);
    if (!rc) rc = budget_trial(1);
    if (rc) return rc;
    /* An endpoint with no registered provider takes the same legacy stop. */
    adapter.provider = 0;
    rc = budget_trial(1);
    if (rc) return rc;
    if (gfx2_present_draw(0, 0, 0, 0, 640, 400) != OS32_ERR_IO) FAIL("present_draw on stopped adapter");
    return 0;
}

void _start(void)
{
    int rc = trial();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}

/* The wrapped bind never allocates a layer. */
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
u32 pgalloc_limit_pfn(void) { __builtin_trap(); }
int pgalloc_alloc_n_owner(u32 owner, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{ __builtin_trap(); }
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { __builtin_trap(); }
void *kmemcpy(void *dst, const void *src, u32 n) { __builtin_trap(); }
