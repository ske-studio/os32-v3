int appslot_gui_present_ok(void) { return 1; }
#include "gfx2_int.h"
#include "display_provider.h"

/* These packed endpoints have no native DRAW. */
int gfx2_bind_draw(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *mode)
{ __builtin_trap(); }
static struct gfx2_surf display;
struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
struct gfx2_surf *gfx2_find_alias(u32 adapter, u32 head, u32 role)
{ return !adapter && !head && role == GFX2_ROLE_DISPLAY ? &display : NULL; }
const GfxBackendV2 gfx2_lost_be = {0};
static GfxBackend packed;
static struct gfx2_adapter a;
static struct gfx2_surf surf;
static int qrc, mrc, calls, swaps, policy, stops;
static struct gfx_provider provider = {.scan_pool = GFX2_POOL_VRAM};
static int stop(void *ctx) { stops++; return 0; }

/* These modes have no native DRAW. */
#include "layer_private.h"
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
int layer_repaint_change(struct layer_head *h, const struct layer_candidate *c, u32 kind)
{ __builtin_trap(); }
u32 gfx2_pal[256];
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
void *kmemcpy(void *dst, const void *src, u32 n) { __builtin_trap(); }
int gfx2_bind_prepare(struct gfx2_adapter *a, u32 h, const GFX2_ModeInfo *m,
                      struct gfx2_binding *next) { __builtin_trap(); }
void gfx2_bind_abort(struct gfx2_adapter *a, struct gfx2_binding *next) { __builtin_trap(); }
void gfx2_bind_commit(struct gfx2_adapter *a, u32 h, struct gfx2_binding *next) { __builtin_trap(); }
int gfx2_raw_ready(struct gfx2_adapter *a, u32 h) { return 0; }
static int reinit_calls;
int gfx_reinit_surface_roles(int finish, int display_only) { reinit_calls++; return 0; }
void gfx2_adapter_lost(struct gfx2_adapter *a, int held)
{
    if (a->state == GFX2_AD_OK) {
        a->gen++;
        a->state = held || a->be->stop(a->ctx) ? GFX2_AD_LOST_HELD : GFX2_AD_LOST;
    } else if (held) {
        a->state = GFX2_AD_LOST_HELD;
    }
}
const GfxBackendV2 gfx2_v1_shim = {0};
static int conn(void *x, u32 i, GFX2_ConnectorInfo *c) { (void)x; (void)i; c->possible_heads=1; c->clone_mask=0; return 0; }
static int mode(void *x, u32 h, u32 f, u32 i, GFX2_ModeInfo *m) { (void)x; (void)h; if (f != 1 || i) return OS32_ERR_INVAL; *m=(GFX2_ModeInfo){.id=7,.fmt=1,.w=640,.h=480}; return 0; }
static int set(void *x,u32 h,u32 cm,const GFX2_ModeInfo *m,const struct gfx2_surf *s) { (void)x;(void)h;(void)cm;(void)m;(void)s; calls++; return mrc; }
static const GfxBackendV2 be = { .enum_conn=conn, .enum_mode=mode, .mode_set=set, .stop=stop };
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i ? 0 : &a; }
int gfx2_caller_get(struct gfx2_caller *c) { c->app_id=1; c->owner=2; return 0; }
i32 gfx_screen_owner(void) { return 1; }
struct gfx2_surf *gfx2_surf_get(u32 sid,u32 owner,int *rc) { (void)owner; *rc=OS32_ERR_STALE; return sid == 1 ? &surf : sid && sid == display.sid ? &display : 0; }
int gfx2_surf_quiesce(struct gfx2_surf *s,u32 dl) { (void)s;(void)dl; return qrc; }
void gfx2_head_detach(struct gfx2_adapter *p, u32 h) { p->head[h].scan_sid = 0; }
void gfx2_scan_ref_swap(struct gfx2_adapter *p,u32 h,struct gfx2_surf *s) { swaps++; p->head[h].scan_sid=s->sid; }
void gfx2_adapter_recovered(struct gfx2_adapter *p) { p->state=GFX2_AD_OK; }
void gfx_policy_scan_changed(void) { policy++; }
int gfx_fullscreen_owner(void) { return 0; }
int v1_bridge_rebind(void) { return 0; }
int gfx2_mode_set(u32,u32,u32,u32,u32);
#ifdef TEST_POWERMAC
static int gate;
int display_provider_present_ok(void) { return gate; }
#endif
static int test(void) {
 a.provider=&provider; a.v1=&packed; a.be=&be; a.flags=GFX2_AF_ACTIVE; a.heads=1; a.caps.connectors=1; a.gen=5;
 surf.sid=1; surf.usage=GFX2_USE_SCANOUT; surf.fmt=1; surf.w=640; surf.h=480;
#ifdef TEST_POWERMAC
 if (gfx2_mode_set(0,0,1,7,1)!=OS32_ERR_BUSY || calls || swaps || policy) return 4;
 gate=1;
#endif
 a.head[0].mode_id=3; a.head[0].conn_mask=2; a.head[0].scan_sid=4;
#ifdef TEST_SCAN_POOL
 display = surf;
 display.sid = 2;
 display.flags = GFX2_SF_ALIAS;
 const u32 pools[] = {GFX2_POOL_VRAM, GFX2_POOL_SYSMEM, 0};
 for (u32 i = 0; i < 3; i++) {
     GFX2_ModeInfo info;
     provider.scan_pool = pools[i];
     surf.pool = pools[i];
     if (gfx2_mode_get(0, 0, GFX2_FMT_INDEX8, 0, &info) || info.reserved != pools[i])
         return 5;
     if (pools[i]) {
         if (gfx2_mode_set(0, 0, 1, 7, surf.sid)) return 5;
         surf.w--;
         if (gfx2_mode_set(0, 0, 1, 7, surf.sid) != OS32_ERR_INVAL) return 5;
         surf.w++;
     }
 }
 int before = calls;
 if (gfx2_mode_set(0, 0, 1, 7, surf.sid) != OS32_ERR_INVAL || calls != before) return 5;
 if (gfx2_mode_set(0, 0, 1, 7, display.sid) || calls != before) return 5;
 a.head[0].mode_id = 3;
 display.w--;
 if (gfx2_mode_set(0, 0, 1, 7, display.sid) || calls != before + 1 || reinit_calls) return 5;
 return 0;
#endif
 qrc=OS32_ERR_TIMEOUT;
 if (gfx2_mode_set(0,0,1,7,1)!=OS32_ERR_TIMEOUT || calls || swaps || policy || a.gen!=5) return 1;
 qrc=0; mrc=OS32_ERR_IO;
 if (gfx2_mode_set(0,0,1,7,1)!=OS32_ERR_IO || calls!=1 || swaps || policy ||
     a.gen!=6 || a.state!=GFX2_AD_LOST || stops!=1 || a.head[0].mode_id!=3 ||
     a.head[0].conn_mask!=2 || a.head[0].scan_sid!=4) return 2;
 mrc=0;
 if (gfx2_mode_set(0,0,1,7,1) || swaps!=1 || policy!=1 || a.head[0].scan_sid!=1 || a.head[0].mode_id!=7 || a.head[0].conn_mask!=1) return 3;
 return 0;
}
void _start(void) { int rc=test(); __asm__ volatile("int $0x80" : : "a"(1), "b"(rc)); __builtin_unreachable(); }
