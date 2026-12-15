/* The production HAL selects this endpoint and publishes the accepted scan. */
#include "gfx2_int.h"
#include "display_provider.h"

enum { OLD_SCAN = 11, NEXT_SCAN = 12, PARENT_SCAN = 23 };

static void init_scans(void)
{
    gfx2_surfs[OLD_SCAN] = (struct gfx2_surf){.sid = OLD_SCAN, .owner = 2,
        .state = GFX2_ST_IDLE, .w = 640, .h = 400, .fmt = GFX2_FMT_INDEX8,
        .usage = GFX2_USE_SCANOUT};
    gfx2_surfs[NEXT_SCAN] = gfx2_surfs[OLD_SCAN];
    gfx2_surfs[NEXT_SCAN].sid = NEXT_SCAN;
    gfx2_surfs[NEXT_SCAN].h = 200;
}

static int issues, publications, mode_rc, wait_rc;
static int (*mode_issue)(const GFX2_ModeInfo *, const struct gfx2_surf *);
static void (*scan_changed)(void);
static int (*bridge_rebind)(void);
static int connector(void *ctx, u32 index, GFX2_ConnectorInfo *info)
{
    info->possible_heads = 1;
    return 0;
}
static int enumerate(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    if (fmt != 1 || i >= 2) return OS32_ERR_INVAL;
    *out = (GFX2_ModeInfo){.id=i+1, .fmt=1, .w=640, .h=gfx2_surfs[OLD_SCAN + i].h};
    return 0;
}
static int issue(void *ctx, u32 head, u32 mask, const GFX2_ModeInfo *mode,
                 const struct gfx2_surf *scan)
{
    issues++;
    return mode_issue ? mode_issue(mode, scan) : mode_rc;
}
static int head_state(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    *out = (GFX2_HeadInfo){.attached = 1, .connector_mask = 1};
    return 0;
}
static GfxBackendV2 endpoint = {.enum_head=head_state, .enum_conn=connector, .enum_mode=enumerate, .mode_set=issue};
const GfxBackendV2 gfx2_v1_shim = {.enum_head=head_state, .enum_conn=connector, .enum_mode=enumerate, .mode_set=issue};
/* These scan candidates use a packed provider without native DRAW. */
static GfxBackend packed_v1;
const GfxBackendV2 gfx2_lost_be = {0};
int __wrap_gfx2_bind_draw(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m)
{ __builtin_trap(); }
/* Ordinary scan candidates belong to a provider that declares a scan pool. */
static const struct gfx_provider candidate_provider = {.scan_pool = GFX2_POOL_VRAM};
static struct gfx2_adapter adapter = {.provider=&candidate_provider, .v1=&packed_v1, .be=&endpoint, .flags=GFX2_AF_ACTIVE, .heads=1,
                                       .caps={.connectors=1}, .gen=5};
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i ? 0 : &adapter; }
int gfx2_caller_get(struct gfx2_caller *c) { c->app_id=1; c->owner=2; return 0; }
i32 gfx_screen_owner(void) { return 1; }
int appslot_gui_present_ok(void) { return 1; }
#ifndef GFX2_REAL_FENCE
void gfx2_adapter_lost(struct gfx2_adapter *a, int held) { __builtin_trap(); }
int gfx2_surf_quiesce(struct gfx2_surf *s, u32 dl) { return wait_rc; }
void gfx2_adapter_recovered(struct gfx2_adapter *a) { a->state=GFX2_AD_OK; }
#endif
#ifdef GFX2_REAL_POLICY
void __real_gfx_policy_scan_changed(void);
void __wrap_gfx_policy_scan_changed(void)
#else
int gfx_fullscreen_owner(void) { return 1; }
void gfx_policy_scan_changed(void)
#endif
{
#ifdef GFX2_REAL_POLICY
    __real_gfx_policy_scan_changed();
#endif
    ++publications;
    if (scan_changed) scan_changed();
}
int v1_bridge_rebind(void) { return bridge_rebind ? bridge_rebind() : 0; }
/* The product rebinds CLIENT and then regenerates the raw aliases. */
static u32 role_reinits;
int gfx_reinit_surface_roles(int finish, int display_only)
{
    role_reinits++;
    return finish ? v1_bridge_rebind() : 0;
}
u32 gfx2_pal[256];
#ifndef GFX2_REAL_BIND
/* No head of this endpoint owns a DRAW binding or selects a fixed scan. */
#include "layer_private.h"
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
int layer_repaint_change(struct layer_head *h, const struct layer_candidate *c, u32 kind)
{ __builtin_trap(); }
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
#ifndef GFX2_REAL_POLICY
void *kmemcpy(void *dst, const void *src, u32 n) { __builtin_trap(); }
#endif
int gfx2_bind_prepare(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m,
                      struct gfx2_binding *next) { __builtin_trap(); }
void gfx2_bind_abort(struct gfx2_adapter *a, struct gfx2_binding *next) { __builtin_trap(); }
void gfx2_bind_commit(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next) { __builtin_trap(); }
int gfx2_raw_ready(struct gfx2_adapter *a, u32 head) { __builtin_trap(); }
#else
/* The planar endpoint must never allocate or submit a VRAM backing. */
#include "gfx2_sw.h"
int gfx2_heap_alloc(struct gfx2_heap *h, u32 bytes, u32 align, u32 *off) { __builtin_trap(); }
int gfx2_gart_alloc(struct gfx2_adapter *a, struct gfx2_surf *s, u32 who) { __builtin_trap(); }
int gfx2_sysmem_alloc(struct gfx2_surf *s, u32 who) { __builtin_trap(); }
int gfx2_heap_free(struct gfx2_heap *h, u32 off) { __builtin_trap(); }
int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_sysmem_free(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_surf_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_map(struct gfx2_surf *s, struct addrspace *as, u32 *va) { __builtin_trap(); }
int gfx2_unmap(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_check_exec(struct gfx2_adapter *a, const struct gfx2_exec *e, u32 *how) { __builtin_trap(); }
int gfx2_emit_hw(struct gfx2_adapter *a, const struct gfx2_exec *e, bool batch) { __builtin_trap(); }
#ifndef GFX2_REAL_BIND
int gfx2_fmt_info(u32 f, struct gfx2_fmt_info *o) { __builtin_trap(); }
#else
int gfx2_session_colors(struct gfx2_adapter *a, const u32 **pal, u32 *count) { __builtin_trap(); }
#endif
#ifndef GFX2_REAL_FENCE
int gfx2_cpu_begin(struct gfx2_surf *s, u32 access, u32 dl) { __builtin_trap(); }
int gfx2_fence_done(struct gfx2_adapter *a, u32 f) { __builtin_trap(); }
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
void gfx2_fence_commit_fail(struct gfx2_adapter *a, u32 f, struct gfx2_surf *d,
                            struct gfx2_surf *s, int rc) { __builtin_trap(); }
#endif
#endif
