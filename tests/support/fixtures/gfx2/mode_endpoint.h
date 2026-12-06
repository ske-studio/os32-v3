/* The production HAL selects this endpoint and publishes the accepted scan. */
#include "gfx2_int.h"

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
static GfxBackendV2 endpoint = {.enum_conn=connector, .enum_mode=enumerate, .mode_set=issue};
const GfxBackendV2 gfx2_v1_shim = {.enum_conn=connector, .enum_mode=enumerate, .mode_set=issue};
/* These scan candidates use a packed provider without native DRAW. */
static GfxBackend packed_v1;
const GfxBackendV2 gfx2_lost_be = {0};
int __wrap_gfx2_bind_draw(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m)
{ __builtin_trap(); }
static struct gfx2_adapter adapter = {.v1=&packed_v1, .be=&endpoint, .flags=GFX2_AF_ACTIVE, .heads=1,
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
