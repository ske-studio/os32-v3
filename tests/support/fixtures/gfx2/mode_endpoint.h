/* The production HAL selects this endpoint and publishes the accepted scan. */
#include "gfx2_int.h"

static struct gfx2_surf scans[2] = {
    {.sid=11, .w=640, .h=400, .fmt=1, .usage=GFX2_USE_SCANOUT},
    {.sid=12, .w=640, .h=200, .fmt=1, .usage=GFX2_USE_SCANOUT}
};
static int issues, publications, mode_rc, wait_rc;
static int (*endpoint_wait)(u32 budget);
static int connector(void *ctx, u32 index, GFX2_ConnectorInfo *info)
{
    info->possible_heads = 1;
    return 0;
}
static int enumerate(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    if (fmt != 1 || i >= 2) return OS32_ERR_INVAL;
    *out = (GFX2_ModeInfo){.id=i+1, .fmt=1, .w=640, .h=scans[i].h};
    return 0;
}
static int issue(void *ctx, u32 head, u32 mask, const GFX2_ModeInfo *mode,
                 const struct gfx2_surf *scan)
{
    issues++;
    return mode_rc;
}
static const GfxBackendV2 endpoint = {.enum_conn=connector, .enum_mode=enumerate, .mode_set=issue};
const GfxBackendV2 gfx2_v1_shim = {0};
static struct gfx2_adapter adapter = {.be=&endpoint, .flags=GFX2_AF_ACTIVE, .heads=1,
                                       .caps={.connectors=1}, .gen=5};
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i ? 0 : &adapter; }
int gfx2_caller_get(struct gfx2_caller *c) { c->app_id=1; c->owner=2; return 0; }
i32 gfx_screen_owner(void) { return 1; }
int appslot_gui_present_ok(void) { return 1; }
struct gfx2_surf *gfx2_surf_get(u32 sid,u32 owner,int *rc)
{
    for (u32 i=0; i<2; i++) if (scans[i].sid == sid) return &scans[i];
    *rc = OS32_ERR_STALE;
    return 0;
}
int gfx2_surf_quiesce(struct gfx2_surf *s, u32 dl) { return endpoint_wait ? endpoint_wait(dl) : wait_rc; }
void gfx2_adapter_recovered(struct gfx2_adapter *a) { a->state=GFX2_AD_OK; }
void gfx2_head_detach(struct gfx2_adapter *a, u32 head) { a->head[head].scan_sid=0; }
void gfx2_scan_ref_swap(struct gfx2_adapter *a,u32 head,struct gfx2_surf *s)
{
    publications++;
    a->head[head].scan_sid=s->sid;
}
void gfx_policy_scan_changed(void) {}
int gfx_fullscreen_owner(void) { return 1; }
int v1_bridge_rebind(void) { return 0; }
