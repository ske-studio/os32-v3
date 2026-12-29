#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"
#include "extended.h"
#include "appslot.h"
#include "shell_service.h"
#include "tests/support/fixtures/fm_control/check.h"

static const WmGfx *wm;
volatile int ring3_in_syscall, ring3_wm_depth;
int appslot_cur(void) { return APP_ID_SHELL; }
AppSlot *appslot_get(int id) { __builtin_trap(); }
int res_owner_get(void) { __builtin_trap(); }
u32 paging_kernel_pd_phys(void) { return 0x123000; }
int appslot_gfx_arm(u32 enable) { __builtin_trap(); }
int gfx_enter_for(int id,u32 mode,u32 *a,u32 *gen) { __builtin_trap(); }
int gfx_leave_for(int id,u32 a) { __builtin_trap(); }
int gfx2_bind_window(u32 window,u32 a,u32 ag,u32 sid,u32 sg,u32 w,u32 h) { __builtin_trap(); }
int gfx2_copy_window(u32 window,GXRect src,int dx,int dy) { __builtin_trap(); }
int gfx2_unbind_window(u32 window) { __builtin_trap(); }
int gfx2_commit_bound(struct gfx2_binding *b,GXRect r) { __builtin_trap(); }
void gfx2_pal_set(u32 first,u32 n,const u32 *rgb) { __builtin_trap(); }
int gfx2_mode_find(struct gfx2_adapter *a,u32 h,u32 id,GFX2_ModeInfo *out) { __builtin_trap(); }
int gfx2_bind_draw(struct gfx2_adapter *a,u32 h,const GFX2_ModeInfo *m) { __builtin_trap(); }
void palette_shadow_set(int i,u8 r,u8 g,u8 b) { __builtin_trap(); }
i32 font_lease_shell_open(const char *p,u32 gen,u32 *id,u32 *size) { __builtin_trap(); }
i32 font_lease_shell_read_at(u32 id,u32 gen,u32 off,void *dst,u32 size) { __builtin_trap(); }
i32 font_lease_shell_validate(u32 id,u32 gen) { __builtin_trap(); }
i32 font_lease_shell_close(u32 id,u32 gen) { __builtin_trap(); }
void boot_settled(void) { __builtin_trap(); }
int boot_rescue(void) { __builtin_trap(); }
int font_guard_run(int (*fn)(void *),void *ctx) { __builtin_trap(); }

static int trusted(const struct caller_access *c)
{
    return c->origin==CALLER_TRUSTED && c->owner==LEDGER_OWNER_GSHELL &&
           c->app_id==APP_ID_SHELL && !c->as && c->pd_phys==paging_kernel_pd_phys();
}

int copy_to_caller(const struct caller_access *c,void *dst,const void *src,u32 n)
{
    if (!trusted(c) || dst!=&wm || n!=sizeof(wm)) return 0;
    kmemcpy(dst,src,n);
    return 1;
}
int copy_caller_bytes(const struct caller_access *c,const void *src,void *dst,u32 n)
{
    if (!trusted(c)) return 0;
    kmemcpy(dst,src,n);
    return 1;
}
int check_caller_read_range(const struct caller_access *c,const void *src,u32 n)
{ return trusted(c) && src && n==4; }

static unsigned begins, transfers, hidden;
int __real_video_begin(struct gfx2_surf *,u32);
int __wrap_video_begin(struct gfx2_surf *s,u32 access)
{
    begins++;
    return __real_video_begin(s,access);
}
int __real_video_bytes(const struct caller_access *,const struct video_view *,u32,u32,u32,u8 *,u32);
int __wrap_video_bytes(const struct caller_access *c,const struct video_view *v,
                       u32 write,u32 row,u32 off,u8 *buf,u32 len)
{
    transfers++;
    return __real_video_bytes(c,v,write,row,off,buf,len);
}

static u8 vram[PAGE_SIZE];
static int kva(void *ctx,const struct gfx2_surf *s,u8 **va)
{
    if (hidden) return OS32_ERR_NOSYS;
    *va=vram+s->gpu_off;
    return 0;
}

static GFX2_VideoRef make_surface(u32 pool,u32 width)
{
    GFX2_SurfaceDesc d;
    u32 sid;
    check(!wm->surface_create(0,width,1,GFX2_FMT_XRGB8888,pool,GFX2_USE_RENDER2D,&sid) &&
          !wm->surface_desc(sid,&d) && d.sid==sid && d.pool==pool,"WM create/desc");
    return (GFX2_VideoRef){sid,d.gen};
}

static void commands(u32 gen,GFX2_VideoRef src,GFX2_VideoRef dst,int error)
{
    static u8 pair[]={81,90,81,240};
    GFX2_VideoUpload u={.h={GFX2_EXT_VIDEO_UPLOAD,sizeof(u)},.f={1,2,1,{src}},
                         .in={{(uptr)pair,0,4,4}}};
    GFX2_VideoBlit b={.h={GFX2_EXT_VIDEO_BLIT,sizeof(b)},.f=u.f,.dst=dst,
        .src={0,0,2,1},.target={0,0,2,1},.op=GFX2_VIDEO_OP_BLIT,.filter=1};
    begins=transfers=0;
    for (int query=1;query>=0;query--) {
        u.check=b.check=query;
        int want=query ? (error==OS32_ERR_NOSYS ? GFX2_HOW_NOSUPPORT :
                          error ? error : GFX2_HOW_SW) : error;
        check(wm->extended(0,gen,&u.h)==want,error==OS32_ERR_BUSY ? "WM owner before path" : "WM upload");
        check(wm->extended(0,gen,&b.h)==want,"WM blit");
        if (query || error) check(!begins && !transfers,"unexpected WM wait/transfer");
    }
    if (!error) {
        int rc;
        struct gfx2_surf *out=gfx2_surf_get(dst.sid,LEDGER_OWNER_GSHELL,&rc);
        check(out && out->kva && begins && transfers,"WM output");
        const u8 *pixels=out->kva;
        check(pixels[2]==255 && pixels[6]==255 && !pixels[0] && !pixels[1] &&
              !pixels[4] && !pixels[5],"WM pixels");
    }
}

void _start(void)
{
    fd=host_call(356,(uptr)"video-wm",0);
    check(fd>=0 && !host_call(93,fd,PAGES*PAGE_SIZE) && !map_pages(PHYS,PAGES*PAGE_SIZE,0),
          "backing pages");
    check(!gfx2_adapter_register(display_provider_for(&v1),GFX2_AF_ACTIVE),"register");
    struct gfx2_adapter *a=gfx2_active();
    GfxBackendV2 device=gfx2_v1_shim;
    device.alloc=device.release=surf_ok;
    device.gart_bind=bind;
    device.gart_unbind=unbind;
    device.kva=kva;
    a->be=&device;
    a->caps.gart_bytes = PAGES * PAGE_SIZE;
    a->caps.fmt_surface |= 1u<<GFX2_FMT_XRGB8888;
    a->caps.offset_align=PAGE_SIZE;
    check(!gfx2_heap_init(&a->heap,0,sizeof(vram)),"VRAM heap");

    u32 user;
    GFX2_SurfaceDesc d;
    check(!gfx2_surface_create(0,1,1,GFX2_FMT_XRGB8888,GFX2_POOL_GART,GFX2_USE_RENDER2D,&user)
          && !gfx2_surface_desc(user,&d),"USER G");
    int rc;
    struct gfx2_surf *g=gfx2_surf_get(user,app.owner,&rc);
    check(g && g->map_as==&app && gfx2_cpu_visible(g),"USER mapped G");
    cr3=paging_kernel_pd_phys();
    check(!gfx2_cpu_visible(g),"WM invisible USER G");
    shell_service_publish(1,1);
    shell_service_wm_mark();
    ring3_wm_depth=1;
    check(!g_shell_service.gfx_table_get(1,sizeof(*wm),&wm) && wm,"WM table");
    GFX2_VideoRef s=make_surface(GFX2_POOL_SYSMEM,1);
    GFX2_VideoRef v=make_surface(GFX2_POOL_VRAM,2);
    commands(a->gen,s,v,0);
    commands(a->gen,(GFX2_VideoRef){user,d.gen},v,OS32_ERR_BUSY);
    check(!wm->surface_free(v.sid) && !wm->surface_free(s.sid),"WM reverse free");
    v=make_surface(GFX2_POOL_VRAM,1);
    s=make_surface(GFX2_POOL_SYSMEM,2);
    commands(a->gen,v,s,0);
    check(!wm->surface_free(s.sid) && !wm->surface_free(v.sid),"WM V plane free");
    hidden=1;
    v=make_surface(GFX2_POOL_VRAM,1);
    s=make_surface(GFX2_POOL_SYSMEM,2);
    commands(a->gen,v,s,OS32_ERR_NOSYS);
    check(!wm->surface_free(s.sid) && !wm->surface_free(v.sid),"WM hidden free");
    ring3_wm_depth=0;
    cr3=app.pd_phys;
    check(!gfx2_surface_free(user),"USER free");
    passed();
}
