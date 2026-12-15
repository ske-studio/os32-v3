/* Keep the real activation/mode driver and the real logical OF aperture.
 * The mock endpoints report into the driver; the event list is observational. */
#define _start registry_abi_probe
#define v1_bridge_rebind abi_probe_rebind
#define gfx2_adapter_lost abi_probe_lost
#define gfx2_head_detach abi_probe_detach
#include "gfx2_backend_reg.c"
#undef gfx2_head_detach
#undef gfx2_adapter_lost
#undef v1_bridge_rebind
#undef _start
#include "sys/dev/video/of_fb/backend_of_fb.c"
#include "expected_red.h"
int gfx2_bind_draw(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *mode) { __builtin_trap(); }
/* No head owns a DRAW binding, both endpoints use ordinary scan candidates
 * and neither is the software shim. */
#include "layer_private.h"
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
int layer_repaint_change(struct layer_head *h, const struct layer_candidate *c, u32 kind)
{ __builtin_trap(); }
u32 gfx2_pal[256];
int gfx2_bind_prepare(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *mode,
                      struct gfx2_binding *next) { __builtin_trap(); }
void gfx2_bind_abort(struct gfx2_adapter *a, struct gfx2_binding *next) { __builtin_trap(); }
void gfx2_bind_commit(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next) { __builtin_trap(); }
int gfx2_raw_ready(struct gfx2_adapter *a, u32 head) { __builtin_trap(); }
int gfx_reinit_surface_roles(int finish, int display_only) { __builtin_trap(); }


enum operation { OLD_STOP, NEW_START, NEW_ISSUE, NEW_STOP, OLD_RESTORE };
static enum operation trace[12];
static u32 events;
static u8 aperture[4] __attribute__((aligned(4)));
static u8 logical[4], client[4];
static const u8 indices[] = {3, 7, 7, 3};
static u8 snapshot[4];
static int stop_fault, switching, grants;
#define old_scan (gfx2_surfs[9])
#define next_scan (gfx2_surfs[12])
int vram_scroll_y;

void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}

static void record(enum operation event)
{
    if (events < sizeof(trace) / sizeof(trace[0])) trace[events] = event;
    ++events;
}

static int old_stop(void *ctx)
{
    record(OLD_STOP);
    const u8 blank[4] = {0};
    if (of_fb_replace(blank, 4, 4)) return OS32_ERR_INVAL;
    return stop_fault ? OS32_ERR_IO : 0;
}

static int candidate_stop(void *ctx)
{
    record(NEW_STOP);
    return 0;
}

static int candidate_issue(void *ctx, u32 head, u32 mask,
                           const GFX2_ModeInfo *mode, const struct gfx2_surf *scan)
{
    record(NEW_ISSUE);
    /* OLD_FINAL for this endpoint only: no issue reached its hardware.
     * The legacy callback conveys the rejection as rc without a landing field. */
    return OS32_ERR_BUSY;
}

static int old_restore(void *ctx, u32 head, u32 mask,
                       const GFX2_ModeInfo *mode, const struct gfx2_surf *scan)
{
    record(OLD_RESTORE);
    return of_fb_replace(snapshot, 4, 4);
}

static int conn(void *ctx, u32 index, GFX2_ConnectorInfo *info)
{
    *info = (GFX2_ConnectorInfo){.possible_heads = 1};
    return 0;
}

static int enum_mode(void *ctx, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *info)
{
    if (fmt != GFX2_FMT_INDEX8 || index) return OS32_ERR_INVAL;
    *info = (GFX2_ModeInfo){.id = 1, .fmt = fmt, .w = 4, .h = 1};
    return 0;
}

int gfx2_surf_quiesce(struct gfx2_surf *s, u32 timeout) { return 0; }
void gfx2_adapter_lost(struct gfx2_adapter *a, int held)
{
    a->state = held ? GFX2_AD_LOST_HELD : GFX2_AD_LOST;
    ++a->gen;
}
int appslot_gui_present_ok(void) { return 1; }
i32 gfx_screen_owner(void) { return 42; }
int gfx_fullscreen_owner(void) { return 0; }
void gfx_policy_scan_changed(void) { ++grants; }

int v1_bridge_rebind(void)
{
    if (!switching) return 0;
    record(NEW_START);
    return gfx2_mode_set(1, 0, 1, 1, next_scan.sid);
}

static int trial(int fault)
{
    struct gfx2_adapter *old = gfx2_adapter_get(0), *candidate = gfx2_adapter_get(1);
    fb = (struct of_fb_desc){.display = aperture, .shadow = client, .width = 4, .height = 1,
                             .pitch = 4, .shadow_pitch = 4};
    live = 1;
    saved = logical;
    remapped = 2;
    scan_index[3] = scan_index[7] = 5;
    if (of_fb_replace(indices, 4, 4)) return 1;
    kmemcpy(snapshot, logical, sizeof(snapshot));
    if (gfx2_mode_set(0, 0, 1, 1, old_scan.sid)) return 1;
    events = grants = 0;
    stop_fault = fault;
    switching = 1;
    int rc = gfx2_adapter_activate(candidate);
    switching = 0;
    if (rc != OS32_ERR_BUSY || events != 3 || trace[0] != OLD_STOP ||
        trace[1] != NEW_START || trace[2] != NEW_ISSUE || grants || gfx2_active() != old ||
        candidate->head[0].scan_sid ||
        old->head[0].scan_sid != (fault ? old_scan.sid : 0) ||
        old_scan.dirty.x != 1 || old_scan.dirty.w != 2) return 2;
    for (u32 i = 0; i < 4; ++i) if (logical[i] || aperture[i]) return 2;
    if (fault) {
        if (old->state != GFX2_AD_LOST_HELD) return 2;
        EXPECTED_RED("K1b endpoint: old stop IO still starts candidate and never restores old image");
        /* The legacy LOST_HELD path has its own stop; test the explicit
         * restoration control on the clean-stop branch below. */
        return 0;
    }
    EXPECTED_RED("K1b endpoint: candidate OLD_FINAL does not stop candidate or restore old image");
    if (gfx2_mode_set(0, 0, 1, 1, old_scan.sid) || events != 4 ||
        trace[3] != OLD_RESTORE || grants != 1 || old->head[0].scan_sid != old_scan.sid) return 2;
    for (u32 i = 0; i < 4; ++i)
        if (logical[i] != indices[i] || aperture[i] != 5) return 3;
    return 0;
}

static int install(void)
{
    static GfxBackendV2 candidate_ops = {OPS};
    static GfxBackend candidate_v1 = {.v2 = &candidate_ops};
    static struct gfx_provider candidate;
    const struct gfx_provider *old = display_provider_for(&v1[0]);
    candidate = *old;
    candidate.v1 = &candidate_v1;
    v1[0].v2 = &ops;
    ops.enum_conn = candidate_ops.enum_conn = conn;
    ops.enum_mode = candidate_ops.enum_mode = enum_mode;
    ops.stop = old_stop;
    ops.mode_set = old_restore;
    candidate_ops.stop = candidate_stop;
    candidate_ops.mode_set = candidate_issue;
    old_scan = (struct gfx2_surf){.sid = 9, .owner = 91, .state = GFX2_ST_IDLE,
        .w = 4, .h = 1, .fmt = GFX2_FMT_INDEX8, .usage = GFX2_USE_SCANOUT, .dirty = {1, 0, 2, 1}};
    next_scan = old_scan;
    next_scan.sid = 12;
    next_scan.adapter = 1;
    caller_ok = 1;
    if (gfx2_adapter_register(old, GFX2_AF_ACTIVE) || gfx2_adapter_register(&candidate, 0))
        return 1;
    gfx2_adapter_get(0)->caps.connectors = gfx2_adapter_get(1)->caps.connectors = 1;
    return 0;
}

void _start(void)
{
    int rc = install();
    if (!rc) rc = trial(0);
    if (!rc) rc = trial(1);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
