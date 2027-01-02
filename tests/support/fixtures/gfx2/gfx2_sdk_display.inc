/* Same address space for the SDK stack, command buffers and the host HAL. */
#ifdef SDK_OF
#include "gfx2_of_model.inc"
extern int bootjson_mode(const char *, unsigned, unsigned *, unsigned *, unsigned *, unsigned *);
#include "sys/hal/gfx/sync/sync_int.h"
static u8 physical[P*H], clut[256][3];
const struct pm_rh_fb *pm_rh_full_framebuffer(void)
{
    static const struct pm_rh_fb fb = {.pa=(uptr)physical, .bytes=sizeof(physical)};
    return &fb;
}
const struct ppc_boot_devices *ppc_boot_devices(void)
{
    static const struct ppc_boot_devices dev = {.fb_va=(uptr)physical, .fb_full_rc=PM_RH_FULL_OK};
    return &dev;
}
void *platform_vram_va(u32 phys) { return (void *)(uptr)phys; }
void fixture_firmware(struct of_fb_desc *);
void display_text_hide(void) {}
int pgalloc_page_owned(u32 pfn,u32 who) { __builtin_trap(); }
int ring3_user_range_ok(u32 p,u32 n) { return !!p; }
int ring3_user_range_writable(u32 p,u32 n) { return !!p; }
int gfxsync_cfg_lookup(const char *key,struct gfxsync_cfg *out) { return OS32_ERR_NOTFOUND; }
u32 cpu_loops_per_tick(void) { return 1; }
int ledger_owner_new(u32 kind,u32 id,const char *name,u32 *out) { *out=42; return 1; }
int kcg_module_ready(void) { return 1; }
void idle_wait_step(void) { __builtin_trap(); }
u32 paging_pte_flags(u32 va) { return 0; }
int paging_gfx2_map(struct addrspace *space,u32 va,u32 pa,u32 n,u32 flags) { __builtin_trap(); }

static void sdk_start_display(void)
{
    struct of_fb_desc d={.width=W,.height=H,.pitch=P,.bytes=sizeof(physical),.shadow_pitch=S,
        .shadow_bytes=sizeof(draw),.protected_rows=2,.display=physical,.shadow=draw,
        .clut=clut,.palette_allowed=display_provider_present_ok};
    fixture_firmware(&d);
    setup(sizeof(draw));
}

static unsigned front(unsigned x,unsigned y) { return physical[y*P+x]; }
#else
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "tests/support/fixtures/fm_control/check.h"
#include "pcm_contract.h"
int serial_gate_active(void) { return 0; }
int serialfs_is_mounted(void) { return 0; }
int snd2_pcm_busy(void) { return 0; }
int pcm_state(void) { return PCM_ST_CLOSED; }

static void sdk_start_display(void)
{
    u32 index, gen;
    pc98_base_init();
    check(!gfx_enter_for(owner,1,&index,&gen),"planar enter");
}

static unsigned front(unsigned x,unsigned y)
{
    unsigned pixel=0;
    for (unsigned p=0;p<4;p++)
        if (banks[dp][p][y*GFX_BPL+x/8] & (128 >> (x%8))) pixel |= 1u<<p;
    return pixel;
}
#endif
#include "extended.h"
#include "userland/lib/gfx/v2/gx_internal.h"
volatile u32 tick_count;

int __wrap_check_caller_read_range(const struct caller_access *c,const void *src,u32 n)
{ return !n || src; }
int __wrap_check_caller_write_range(const struct caller_access *c,void *dst,u32 n)
{ return !n || dst; }
int __wrap_copy_caller_bytes(const struct caller_access *c,const void *src,void *dst,u32 n)
{ kmemcpy(dst,src,n); return 1; }
int __wrap_copy_to_caller(const struct caller_access *c,void *dst,const void *src,u32 n)
{ kmemcpy(dst,src,n); return 1; }

static int identity(u32 *id,u32 *ledger,u32 *generation)
{
    struct caller_access c={0};
    caller_access_get_user(&c);
    *id=c.app_id;
    *ledger=c.owner;
    *generation=c.generation;
    return 0;
}

static KernelAPI api={
    .caller_identity=identity,.gfx2_adapter_gen=gfx2_adapter_gen,
    .gfx2_surface_create=gfx2_surface_create,.gfx2_surface_desc=gfx2_surface_desc,
    .gfx2_surface_free=gfx2_surface_free,.gfx2_surface_free_ref=gfx2_surface_free_ref,
    .gfx2_submit=gfx2_submit,.gfx2_fence_wait=gfx2_fence_wait,
    .gfx2_extended=gfx2_extended,.gfx2_ext_caps=gfx2_ext_caps,.gfx2_present_draw=gfx2_present_draw
};
KernelAPI *kapi=&api;
static struct gx_queue queue;
static GX gx={.owner=&gx,.api=&api,.queue=&queue};
static GXSurface screen={.gx=&gx,.screen=1};

static void bind_display(void)
{
    sdk_start_display();
    struct gfx2_adapter *a=gfx2_active();
    gx.a=a->index;
    gx.ag=a->gen;
    gx.screen=&screen;
    identity(&gx.app,&gx.ledger,&gx.generation);
    u32 sid;
    check(!gfx2_screen_surface(gx.a,0,GFX2_ROLE_DRAW,&sid) &&
          !gfx2_surface_desc(sid,&screen.desc),"bind DRAW");
}
