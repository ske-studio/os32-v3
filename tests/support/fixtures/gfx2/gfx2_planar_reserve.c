#define GFX2_REAL_POLICY
#include "mode_endpoint.h"
int gfx2_planar_bound(void) { return 0; }

#include "surface_endpoint.h"
#include "expected_red.h"

struct gfx2_adapter *gfx2_active(void) { return &adapter; }
int ring3_call_from_user(void) { return 1; }
int appslot_cur(void) { return 1; }
int gfx_kernel_framebuffer(struct gfx_kernel_fb *fb)
{
    *fb = (struct gfx_kernel_fb){.width = 640, .height = 400, .pitch = 80};
    return 0;
}
#include "sys/hal/gfx/gfx_core_bridge.inc"

static const struct surface_ref client = {0, 7}, expired_client = {0, 6};
static const struct surface_ref display[] = {{1, 7}, {2, 7}, {3, 7}, {4, 7}};
static const struct surface_ref expired_display[] = {{1, 6}, {2, 7}, {3, 7}, {4, 7}};
static int pending_result;

static int pending_probe(const GFX2_ModeInfo *mode, const struct gfx2_surf *scan)
{
    /* Run valid USER calls before the device accepts the new scan. */
    struct lease_view view = {0};
    struct surface_lease_result bundle = {0};
    GFX_Framebuffer old_fb = {0};
    const u32 prior_sources = sources, prior_maps = maps;
    int one = surface_api_lease(LEDGER_ROLE_CLIENT, &client, LEDGER_PERM_RW, &view);
    int four = surface_api_bundle(LEDGER_ROLE_DISPLAY, display, 4, LEDGER_PERM_RW, &bundle);
    int wrong_one = surface_api_lease(LEDGER_ROLE_DISPLAY, display, LEDGER_PERM_RW, &view);
    int wrong_four = surface_api_bundle(LEDGER_ROLE_CLIENT, &client, 1, LEDGER_PERM_RW, &bundle);
    int stale_one = surface_api_lease(LEDGER_ROLE_CLIENT, &expired_client, LEDGER_PERM_RW, &view);
    int stale_four = surface_api_bundle(LEDGER_ROLE_DISPLAY, expired_display, 4, LEDGER_PERM_RW, &bundle);
    gfx_framebuffer_bridge(&old_fb);
    if (one || four || wrong_one != OS32_ERR_INVAL || wrong_four != OS32_ERR_INVAL ||
        stale_one != OS32_ERR_STALE || stale_four != OS32_ERR_STALE ||
        sources != prior_sources + 7 || maps != prior_maps + 6 ||
        bundle.count != 4 || !view.token || !old_fb.planes[0] ||
        old_fb.height != 400 || old_fb.width != 640) {
        pending_result = 4;
        return OS32_ERR_INVAL;
    }
    EXPECTED_RED("K1c pending: public single/bundle enter source and map; old framebuffer is still exported");
    return OS32_ERR_BUSY;
}

static int trial(void)
{
    init_scans();
    init_planar_records();
    struct lease_view old;
    if (gfx2_mode_set(0, 0, 1, 1, OLD_SCAN) ||
        surface_api_lease(LEDGER_ROLE_CLIENT, &client, LEDGER_PERM_RW, &old)) return 1;
    const u32 old_pte = ptes[0];
    struct surface_query_result old_client, old_display;
    if (surface_api_query(LEDGER_ROLE_CLIENT, &old_client) ||
        surface_api_query(LEDGER_ROLE_DISPLAY, &old_display)) return 1;

    /* Inject no-space at the reachable pre-issue wait and at endpoint rejection. */
    wait_rc = OS32_ERR_NOSPC;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) != OS32_ERR_NOSPC || issues != 1 || publications != 1)
        return 2;
    wait_rc = 0;
    mode_rc = OS32_ERR_NOSPC;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) != OS32_ERR_NOSPC || issues != 2 || publications != 1 ||
        unmaps || adapter.head[0].scan_sid != OLD_SCAN || space.leases[0].token != old.token ||
        ptes[0] != old_pte || ledger_surfaces[0].gen != 7) return 2;
    struct surface_query_result after;
    if (surface_api_query(LEDGER_ROLE_CLIENT, &after) ||
        after.desc[0].ref.sid != old_client.desc[0].ref.sid ||
        after.desc[0].ref.generation != old_client.desc[0].ref.generation ||
        surface_api_query(LEDGER_ROLE_DISPLAY, &after) || after.count != old_display.count) return 2;
    for (u32 i = 0; i < after.count; ++i)
        if (after.desc[i].ref.sid != old_display.desc[i].ref.sid ||
            after.desc[i].ref.generation != old_display.desc[i].ref.generation) return 2;

    if (surface_api_unlease(old.token) || ptes[0] ||
        surface_api_lease(LEDGER_ROLE_CLIENT, &client, LEDGER_PERM_RW, &old) ||
        space.leases[0].generation != client.generation || !ptes[0]) return 3;

    mode_issue = pending_probe;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) != OS32_ERR_BUSY ||
        pending_result || publications != 1 || adapter.head[0].scan_sid != OLD_SCAN) return 4;
    mode_issue = 0;
    mode_rc = 0;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) || adapter.head[0].scan_sid != NEXT_SCAN ||
        gfx2_mode_set(0, 0, 1, 1, OLD_SCAN) || adapter.head[0].scan_sid != OLD_SCAN ||
        issues != 5 || publications != 3) return 5;
    return 0;
}

void _start(void)
{
    int rc = trial();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
