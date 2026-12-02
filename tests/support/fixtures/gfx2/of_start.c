#include "sys/hal/gfx/gfx_core.c"
#include "sys/dev/video/of_fb/backend_of_fb.h"
static int ready, inits, enters, regs, binds, bad;
unsigned input_test_irq;
u32 gfx_surface_unready;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
static struct ledger_surface client = {.first=128,.npages=128,.planes=1,.format=GFX_FMT_PACKED8};
static const GfxMode mode = {.width=800,.height=600,.format=GFX_FMT_PACKED8,.pitch=800};
static void init(void) { inits++; }
static void enter(void) { if (!gfx_is_started() || gfx_current_height!=600) bad++; enters++; }
GfxBackend gfx_backend_of_fb = {.name="of_fb",.init=init,.enter=enter,.probe=of_fb_ready,.modes=&mode,.mode_count=1};
int of_fb_ready(void) { return ready; }
int of_fb_bind(const struct of_fb_desc *d) { return -1; }
void of_fb_unbind(void) {}
void gfxsync_unbind(GfxSyncCtx *c) {}
int gfx2_sync_publish(u32 kind,u32 head,GfxSyncCtx *ctx) {return 0;}
struct gfx2_adapter *gfx2_active(void) { return 0; }
int gfx2_adapter_register(const struct gfx_provider *device, u32 flags)
{
    if (device != display_provider_by_kind(LEDGER_SF_OF_FB) || device->v1 != &gfx_backend_of_fb || !(flags&GFX2_AF_ACTIVE)) bad++;
    regs++; return 0;
}
struct ledger_surface *ledger_surface_find(u32 backend,u32 role)
{
    return backend==LEDGER_SF_OF_FB && role==LEDGER_ROLE_CLIENT ? &client : 0;
}
int v1_bridge_rebind(void) { binds++; return 0; }
u32 paging_current_cr3(void) {return 0;}
u32 paging_kernel_pd_phys(void) {return 0;}
void paging_load_cr3(u32 p) {}
int lease_revoke_surface(u32 sid) {return 0;}
int ledger_surface_regen(u32 sid,const struct ledger_surface *s) {return 1;}
void display_provider_console_return(void) {}
void palette_shadow_reset(void) {}
void gfx2_pal_reset16(void) {}
int con_sink_is_enabled(void) {return 1;}
int res_owner_get(void) {return 0;}
int input_display_restore_lock(unsigned int *p) {return -1;}
void appslot_gfx_resource_acquire(int owner) {}
static int run(void)
{
    ledger_surfaces[0]=client;
    ledger_surfaces[0].role=LEDGER_ROLE_DISPLAY;
    ledger_surfaces[0].backend=LEDGER_SF_OF_FB;
    gfx_prepare_backend();
    gfx_init_mode(0);
    if (regs || enters || gfx_is_started() || g_backend==&gfx_backend_of_fb ||
        display_provider_for(g_backend)->start_selected_mode) return 1;
    ready=1;
    gfx_init_mode(1);
    if (bad || regs!=1 || enters!=1 || inits!=1 || !binds || g_backend!=&gfx_backend_of_fb ||
        display_provider_for(g_backend)->start_selected_mode) return 2;
    return 0;
}
void _start(void) { __asm__ volatile("int $0x80" :: "a"(1),"b"(run())); __builtin_unreachable(); }
