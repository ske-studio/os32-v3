#include "overlay_row.h"
#include "layer_private.h"
/* Exercise the public DRAW entry points using the GeForce device callbacks. */
#define GF_DISPLAY_FENCE
#define GFX2_PACKED_CORE
#define _start session_probe
#include "gfx2_session_switch.c"
#undef _start
#include "sys/dev/video/geforce/gf_draw_transfer.h"
#include "sys/dev/video/geforce/display/api.h"
#include "session.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/vram_layout.h"
#include "sys/dev/video/geforce/feature5.h"

i32 gf5_tile_find(struct gf5 *, u32 *)
{
    check(0, "unexpected tile find");
    return GF5_EBUSY;
}

i32 gf5_tile_set(struct gf5 *, u32, const struct gf5_tile *)
{
    check(0, "unexpected tile set");
    return GF5_EBUSY;
}

i32 gf5_tile_clear(struct gf5 *, u32)
{
    check(0, "unexpected tile clear");
    return GF5_EBUSY;
}

unsigned packed_frees;
int stop_results[8], direct;
static struct gf_foundation foundation;
static struct gf2_chan channel = {.f=&foundation};
static struct gf3_ctx accel = {.ch=&channel};
static struct gf4_state state;
static struct gf4_route routes[] = {
    {.type=GF4_TMDS,.head_mask=1,.or_mask=1},
    {.connector=1,.type=GF4_TMDS,.head_mask=2,.or_mask=2,.i2c_index=1},
};
static struct gf4_ctx display = {
    .ch=&channel,.accel=&accel,.state=&state,.routes=routes,.nroutes=2,
};
enum { HEAD1_MODE=5 };
static u32 scan_start[GF4_HEADS], failed_lut_start;
static int set_scan(struct gf4_ctx *c, const struct gf4_route *r, u32 id,
                    const struct gf3_surface *s, const u8 *palette, u32 dl)
{
    u8 head=r->head;
    check((r->head_mask & (1u << head)) &&
          !(c->state->head[1-head].route.or_mask & r->or_mask),"GF distinct outputs");
    check(c->state->mode_connector[id-1]==r->connector,"GF mode connector");
    struct gf4_head_image *image=&c->state->head[head];
    struct gf4_head_image previous=*image;
    u32 old_start=scan_start[head];
    scan_start[head]=s->off;
    image->enabled=true;
    image->mode=c->state->modes[id-1];
    image->route=*r;
    image->front=*s;
    if (palette && gf4_palette_set(c,head,0,256,palette)) {
        scan_start[head]=old_start;
        *image=previous;
        return GF4_ESTATE;
    }
    return 0;
}
static int extensions=1, block_reads, fail_ddc;
static int read_ddc(struct gf4_ctx *c,u8 bus,u8 block,u8 *bytes,u32 dl)
{
    if (block) ++block_reads;
    if (fail_ddc) return GF4_EDDC;
    kmemset(bytes,0,128);
    kmemset(bytes+1,255,6);
    bytes[20]=128;
    bytes[126]=extensions;
    bytes[57]=0xfc; bytes[59]='A'+bus; bytes[60]=' '; bytes[61]=10;
    for (unsigned i=0; i<127; i++) bytes[127]-=bytes[i];
    return 0;
}
static u32 cr_index, cursor_ctl;
static int cursor_read(void *p, u32 bar, u32 reg, u32 width, u32 *v)
{
    *v = reg == 0x6013d5 && cr_index == 0x31 ? cursor_ctl : 0;
    return 0;
}
static int cursor_write(void *p, u32 bar, u32 reg, u32 width, u32 v)
{
    if (reg == 0x600800 || reg == 0x602800) scan_start[(reg >> 13) & 1] = v;
    if (reg == 0x6013d4) cr_index = v;
    if (reg == 0x6013d5 && cr_index == 0x31) cursor_ctl = v;
    return 0;
}
static int power_on(struct gf4_ctx *c, u8 head, enum gf4_dpms mode, u32 dl) { return mode == GF4_ON ? 0 : GF4_EINVAL; }
static const struct gf4_test_ops display_ops = {.ctx=&display,.set_mode=set_scan,.dpms_set=power_on,.ddc_read=read_ddc,
#ifdef MODE_LAYERS
    .dpms_set=gf4_dpms_set,
#endif
    .cursor_show=gf4_cursor_show};
static const struct gf4_test_ops *slot=&display_ops;
static struct gf_vram_reservation_node home;
extern const GfxBackendV2 gf_backend_v2;
static int point_rc, fail_lut=-1;
static unsigned points, emits, lut_calls;
static unsigned fence_waits, fail_wait_from;
static int point(void *unused) { ++points; return point_rc; }
static u32 bar[GF_VRAM_SIZE_REG/4+1];
static u8 staging[GF3_STAGING_BYTES];
static struct geforce_platform platform = {.point=point};
static const GeforceModuleContext module = {.platform=&platform,.display_out=&slot};
const GeforceModuleContext *geforce_context=&module;
int gf2_fault_check(struct gf2_chan *c) { return 0; }
int gf2_fence_poll(struct gf2_chan *c, struct gf2_fence f, int *done) { __builtin_trap(); }
int gf2_fence_wait(struct gf2_chan *c, struct gf2_fence f, u32 dl)
{
    ++fence_waits;
    return fail_wait_from && fence_waits>=fail_wait_from ? GF2_ETIME : 0;
}
#ifndef GF_HANDOFF
i32 gf4_palette_set(struct gf4_ctx *c,u8 h,u32 first,u32 n,const u8 *v)
{
    ++lut_calls;
    if (h==fail_lut) { failed_lut_start=scan_start[h]; return GF4_EBUSY; }
    kmemcpy(c->state->head[h].palette+3*first,v,3*n);
    return 0;
}
#endif
/* SURFACE2D destination and GDI rectangle fields shared with preflight. */
static inline void decode_destination(const u32 *v, u32 *off, u32 *stride)
{
    *off = v[3];
    *stride = v[1] >> 16;
}

static inline struct gf3_rect decode_rectangle(const u32 *v)
{
    return (struct gf3_rect){v[0] >> 16, v[0] & 65535, v[1] >> 16, v[1] & 65535};
}

#ifdef GF_HANDOFF
static unsigned fills, parent_lut_calls;
static void handoff_fill(u8 sub, u16 method, const u32 *data, u16 n)
{
    static u32 off, stride, color;
    if (sub == GF3_SUBC_SURFACE2D && method == 0x300 && n == 4)
        decode_destination(data, &off, &stride);
    if (sub == GF3_SUBC_GDI && method == 0x3fc) color = data[0];
    if (sub != GF3_SUBC_GDI || method != 0x400) return;
    check(lut_calls == parent_lut_calls && fills < PARENT_HEADS && n == 2, "GF fill count");
    const struct gf3_surface *s = &state.head[fills++].front;
    struct gf3_rect r = decode_rectangle(data);
    check(off == s->off && stride == s->pitch && !r.x && !r.y &&
          r.w == s->width && r.h == s->height && !color, "GF fill rectangle");
    for (u32 y = 0; y < r.h; y++) kmemset(scan + off + y*stride, color, r.w * (1u << s->fmt));
}
#endif

int gf2_emit(struct gf2_chan *c,u8 sub,u16 method,bool ni,const u32 *data,u16 n,u32 dl)
{
    ++emits;
#ifdef GF_HANDOFF
    if (sub != GF3_SUBC_M2MF) {
        handoff_fill(sub, method, data, n);
        return 0;
    }
#endif
    check(sub==GF3_SUBC_M2MF,"GF DMA channel");
    if (method==0x184) check(n==2 && data[0]==GF3_HANDLE_PCI_DMA &&
                             data[1]==GF3_HANDLE_VRAM_DMA,"GF DMA direction");
    if (method==0x30c) for (u32 y=0;y<data[5];++y) {
        u32 src=data[0]+y*data[2], dst=data[1]+y*data[3], bytes=data[4];
        check(src+bytes<=sizeof(staging) && dst+bytes<=sizeof(scan),"GF DMA span");
        kmemcpy(scan+dst,staging+src,bytes);
    }
    return 0;
}
int gf2_fence_emit(struct gf2_chan *c,struct gf2_fence *f,u32 dl) { *f=(struct gf2_fence){1,++c->seq}; return 0; }
int gf2_kick(struct gf2_chan *c) { __builtin_trap(); }

static int clock_us(void *ctx,u32 *now) { *now=1; return 0; }
int gf4_ddc_probe(struct gf4_ctx *c,u8 bus,u32 dl) { return fail_ddc ? GF4_EDDC : 0; }
#ifndef GF_HANDOFF
i32 gf4_flip_complete(struct gf4_ctx *c,u8 h,u32 dl) { __builtin_trap(); }
void gf_irq_snapshot(struct gf_foundation *f,struct gf_irq_stats *s) { __builtin_trap(); }
#endif

/* Page runs are owned until the matching free, including across a second bind. */
static unsigned draw_pages;
static u8 draw_memory[sizeof(scratch)] __attribute__((aligned(PAGE_SIZE)));
static u32 next_page;
static u32 live[sizeof(scratch)/PAGE_SIZE];
int __real_pgalloc_alloc_n_owner(u32,int,u32,u32,u32,u32 *);
int __real_pgalloc_free_n_owner(u32,u32,int);
int __wrap_pgalloc_alloc_n_owner(u32 who,int n,u32 first,u32 end,u32 flags,u32 *pfn)
{
    if (taking_layer || taking_dirty) return __real_pgalloc_alloc_n_owner(who,n,first,end,flags,pfn);
    if (!capacity || (u32)n>capacity-next_page) return 0;
    live[next_page]=who;
    *pfn=V2P(draw_memory)/PAGE_SIZE+next_page;
    next_page+=n; draw_pages+=n;
    return 1;
}
int __wrap_pgalloc_free_n_owner(u32 who,u32 pfn,int n)
{
    for (unsigned j=0; j<4; ++j) if (P2V(pfn*PAGE_SIZE)==bases[j] || P2V(pfn*PAGE_SIZE)==dirty_storage[j])
        return __real_pgalloc_free_n_owner(who,pfn,n);
    u32 i=pfn-V2P(draw_memory)/PAGE_SIZE;
    check(i<next_page && live[i]==who,"GF backing owner");
    live[i]=0; draw_pages-=n;
    return 1;
}

static void submit(GFX2_Op op)
{
    u32 done, fence;
    check(!gfx2_submit(0,&op,1,gfx2_adapters[0].gen,&done,&fence) && done==1,"GF submit");
}

static void drawing(u32 d, u32 pitch)
{
    u8 src[3][6]={{1,2,7,4,5,6},{9,7,11,12,13,14},{15,16,17,18,19,20}};
    u8 expected[3][6], got[3][6];
    kmemcpy(expected,src,sizeof(src));
    for (int y=0;y<2;++y) for (int x=0;x<5;++x)
        if (src[y][x]!=7) expected[y+1][x+1]=src[y][x];
    submit((GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=d,.dw=6,.dh=3,.pitch=6,.data=(uptr)src});
    submit((GFX2_Op){.op=GFX2_OP_COPY,.flags=GFX2_F_SRCKEY,.rop=GFX2_ROP_SRCCOPY,
        .src=d,.dst=d,.dx=1,.dy=1,.dw=5,.dh=2,.sw=5,.sh=2,.skey={7,7}});
    submit((GFX2_Op){.op=GFX2_OP_READBACK,.src=d,.sw=6,.sh=3,.pitch=6,.data=(uptr)got});
    check(!memcmp(got,expected,sizeof(got)) && !gfx2_present_draw(0,0,0,0,6,3),"GF overlap");
    for (int y=0;y<3;++y) check(!memcmp(scan+y*pitch,expected[y],6),"GF overlap front");
    u32 s;
    GFX2_SurfaceDesc desc;
    check(!gfx2_surface_create(0,7,3,GFX2_FMT_INDEX8,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&s) &&
          !gfx2_surface_desc(s,&desc) && desc.pitch!=pitch,"GF window surface");
    submit((GFX2_Op){.op=GFX2_OP_COPY,.rop=GFX2_ROP_SRCCOPY,.src=d,.dst=s,
        .sx=1,.sw=3,.sh=2,.dw=3,.dh=2});
    check(!gfx2_bind_window(1,0,gfx2_active()->gen,s,desc.gen,7,3) &&
          !gfx2_copy_window(1,(GXRect){1,0,2,2},25,7) &&
          !gfx2_present_draw(0,0,25,7,2,2) && !gfx2_unbind_window(1),"GF window");
    for (int y=0;y<2;++y) check(!memcmp(scan+(y+7)*pitch+25,expected[y]+2,2),"GF window front");
    u8 mask=0xa0;
    submit((GFX2_Op){.op=GFX2_OP_MONO,.dst=d,.dx=40,.dy=4,.dw=4,.dh=1,
        .fg={0xeb,0},.bg={0,GFX2_CX_TRANSPARENT},.pitch=1,.data=(uptr)&mask});
    check(!gfx2_present_draw(0,0,40,4,4,1) && scan[4*pitch+40]==0xeb &&
          scan[4*pitch+41]==0x93 && scan[4*pitch+42]==0xeb && scan[4*pitch+43]==0x93,
          "GF transparent holes");
    mask=0;
    unsigned submitted=emits, syncs=points;
    submit((GFX2_Op){.op=GFX2_OP_MONO,.dst=d,.dx=40,.dy=4,.dw=4,.dh=1,
        .fg={0xeb,0},.bg={0,GFX2_CX_TRANSPARENT},.pitch=1,.data=(uptr)&mask});
    check(!gfx2_present_draw(0,0,40,4,4,1) && submitted==emits && syncs==points,"GF empty dirty");
    check(!gfx2_surface_free(s),"GF window free");
}

static void recovery(u32 d,u32 candidate)
{
    struct gfx2_adapter *a=gfx2_active();
    u8 pixel=1;
    submit((GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=d,.dw=1,.dh=1,.pitch=1,.data=(uptr)&pixel});
    point_rc=OS32_ERR_IO;
    check(gfx2_present_draw(0,0,0,0,1,1)==OS32_ERR_IO && a->state==GFX2_AD_LOST,"GF fault");
    point_rc=0;
    u32 gen=a->gen, old_pages=draw_pages, frees=packed_frees;
    if (RECOVERY==8) {
        check(!gfx2_mode_set(0,0,1,1,candidate) && a->state==GFX2_AD_OK,"GF recover mode");
        u32 fresh;
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&fresh) && fresh!=d &&
              gfx2_surface_desc(d,&(GFX2_SurfaceDesc){0})==OS32_ERR_STALE,"GF fresh sid");
        submit((GFX2_Op){.op=GFX2_OP_READBACK,.src=fresh,.sw=1,.sh=1,.pitch=1,.data=(uptr)&pixel});
        check(!pixel,"GF fresh pixel");
        passed();
    }
    channel.epoch++;
    accel.epoch=channel.epoch;
    foundation.mapped=true;
    display.ready=display.accepting=true;
    fence_waits=0;
    if (RECOVERY==2) fail_wait_from=2;
    check(gfx2_mode_set(0,0,1,1,candidate)==OS32_ERR_IO && a->gen==gen &&
          fence_waits==2 && draw_pages==old_pages && packed_frees==frees+2 &&
          a->state==(RECOVERY==2 ? GFX2_AD_LOST_HELD : GFX2_AD_LOST),"GF recovery stop");
    gui=0;
    check(gfx2_display_leave(0)==(RECOVERY==2 ? OS32_ERR_IO : 0) &&
          draw_pages==(RECOVERY==2 ? old_pages : 0),"GF recovery leave");
    passed();
}

static void restore_parent_draw(const u8 *data)
{
    u32 color = 0x197bce, applied;
    check(!gfx2_palette_apply(0,239,1,&color),"GF parent color");
    check(!enter_child(),"GF child enter");
    u32 child_color=0xaa4422;
    check(!gfx2_palette_apply(0,239,1,&child_color),"GF child color");
    check(!gfx2_display_leave(0),"GF child leave");
    check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1,"GF parent resume");
    appslot_gfx_owner_exit(APP_ID_MIN);
    owner=APP_ID_SHELL;
    appslot_switch_to(owner);
    check(!gfx2_palette_get(0,239,1,&applied) && applied==color,"GF parent LUT");
    check(!memcmp(scan+state.head[1].front.off+state.head[1].front.pitch+24,data,2),"GF parent pixels");
    check(!memcmp(state.head[1].palette+3*239,(u8[]){0x19,0x7b,0xce},3),"GF parent hardware LUT");
}

static struct gf4_head_image home_image;

static void enter_home(void)
{
    enter();
    state.head[0]=home_image;
    state.head[1]=(struct gf4_head_image){0};
    gf_v2_enter_palette();
}

static int query_palette(GFX_ScreenInfo *out)
{
    *out=(GFX_ScreenInfo){.lease_first=16,.lease_count=240};
    return 0;
}

static void palette_session(unsigned width, unsigned height)
{
    const char *name=RECOVERY==9 ? "GF TrueColor parent palette" :
                     RECOVERY==10 ? "GF legacy palette kept" :
                     RECOVERY==11 ? "GF INDEX8 parent palette" : "GF TrueColor parent palette";
    u32 home_sid, target, sid, color=0x197bce, got;
    struct gfx2_adapter *a=gfx2_active();
    gfx_set_palette_hal(3,2,4,6);
    check(!gfx2_palette(0,20,1,&color) &&
          !gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&home_sid),name);
    if (RECOVERY!=11)
        check(!gfx2_surface_create(0,width,height,GFX2_FMT_RGB565,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&target) &&
              !gfx2_mode_set(0,0,1,2,target),name);
    if (RECOVERY!=10) check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),name);
    if (RECOVERY==10) {
        unsigned before=lut_calls, gen=a->gen;
        gfx_set_palette_hal(3,7,8,9);
        check(!gfx_lease_palette(20,1,(u8[]){1,2,3}) && lut_calls==before &&
              a->gen==gen && a->state==GFX2_AD_OK,name);
        color=0x112233;
    } else {
        u32 child=0x432101;
        check(!enter_child(),name);
        /* The child inherits RGB565. Select INDEX8 before changing its palette. */
        if (RECOVERY==9)
            check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&home_sid) &&
                  !gfx2_mode_set(0,0,1,1,home_sid),name);
        check(!gfx2_palette(0,20,1,&child) && !gfx2_display_leave(0) &&
              gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1,name);
        appslot_gfx_owner_exit(APP_ID_MIN);
        owner=APP_ID_SHELL;
        appslot_switch_to(owner);
    }
    if (RECOVERY!=11) {
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&home_sid) &&
              !gfx2_mode_set(0,0,1,1,home_sid),name);
    }
    GFX2_SessionInfo info;
    u32 low=RECOVERY==10 ? 0x778899 : 0x224466;
    check(!gfx2_session_info(0,&info) && info.colors==256 && state.head[0].front.fmt==GF3_INDEX8 &&
          !state.head[0].front.off && !gfx2_palette_get(0,20,1,&got) && got==color &&
          !gfx2_palette_get(0,3,1,&got) && got==low &&
          !memcmp(state.head[0].palette+60,(u8[]){color>>16,color>>8,color},3) &&
          !memcmp(state.head[0].palette+9,(u8[]){low>>16,low>>8,low},3),name);
    if (RECOVERY==11)
        check(!gfx2_surface_create(0,width,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&target) &&
              !gfx2_mode_set(0,1,2,HEAD1_MODE,target) &&
              !memcmp(state.head[0].palette,state.head[1].palette,768),name);
    passed();
}

enum { width=640, height=32, pitch=RECOVERY==13 ? 640 : 704 };
#ifdef MODE_LAYERS
#include "published.h"
#include "sys/dev/video/geforce/internal.h"
int copy_caller_bytes(const struct caller_access *c,const void *src,void *dst,u32 n)
{
    kmemcpy(dst,src,n);
    return 1;
}
#endif

/* This model has no readback path, so DRAW stays in RAM. */
static int ram_draw_check(void *ctx, const struct gfx2_exec *ex)
{
    return ex->op->op == GFX2_OP_READBACK ? OS32_ERR_NOSYS : gf_backend_v2.check(ctx, ex);
}

static void setup_gf_display(void)
{
    GfxBackend *backend=DISPLAY_FALLBACK_BACKEND;
#ifdef GF_HANDOFF
    alternate=*backend;
    backend=&alternate;
#endif
    platform.display_va=(volatile u8 *)scan; platform.bar0_va=(volatile u8 *)bar;
    platform.display_phys=(uptr)scan;
    platform.bar0_phys=(uptr)bar;
    foundation.io.timing.clock_us=clock_us;
    channel.state=GF2_RUN; channel.epoch=1; channel.staging_live=true;
    channel.staging.va=staging; channel.staging.size=sizeof(staging);
    gf_v2_inst.gart.epoch=1; display.ready=display.accepting=true;
    accel.ready=true; accel.epoch=1;
    gf_v2_inst.g3=&accel; gf_v2_inst.ch=&channel; gf_v2_inst.epoch=1;
    channel.B=foundation.imem.vram_bytes=sizeof(scan);
    /* Keep the home reservation padded even for the aligned mode. */
    if (gf_vram_registry_init(&channel) ||
        gf_vram_reserve(&channel,&home,0,704*height,&home)) __builtin_trap();
    state.head[0].enabled=1;
    state.head[0].route=routes[0];
    scan_start[0]=scan_start[1]=0;
    state.head[0].mode.id=1;
    state.head[0].front=(struct gf3_surface){.bytes=pitch*height,.pitch=pitch,.width=width,
        .height=height,.fmt=GF3_INDEX8,.reservation_id=home.value.reservation_id,
        .generation=home.value.generation};
    state.nmodes=3;
    state.modes[0]=(struct gf4_mode){.id=1,.fmt=GF3_INDEX8,
        .t={.hd=width,.vd=height,.ht=800,.vt=525,.khz=25175}};
    for (int i=1;i<3;++i) {
        state.modes[i]=state.modes[0];
        state.modes[i].id=i+1;
        state.modes[i].fmt=i==1 ? GF3_RGB565 : GF3_XRGB8888;
    }
    state.modes[3]=state.modes[0];
    state.modes[3].id=4;
    state.modes[3].t.hd=512;
    state.modes[4]=state.modes[0];
    state.modes[4].id=HEAD1_MODE;
    state.mode_connector[4]=routes[1].connector;
    state.nmodes=5;
#ifdef MODE_LAYERS
    if (RECOVERY==13) {
        check(published.v2 && published.layers && published.native_ops &&
              scan_ops.set_mode && scan_ops.dpms_set,"GF published slots");
        *backend=published;
        backend->name="fixture";
        backend->mode_count=1;
        backend->modes=&mode;
        backend->init=initialize;
        backend->shutdown=shutdown;
        backend->present_rect=present;
        backend->set_palette=set_palette;
        v2=*published.v2;
    } else
#endif
    {
        v2=gf_backend_v2;
        backend->layers=&gf_cursor_layers;
        backend->native_ops=&gf_draw_ops;
        backend->native_provider=&gf_v2_inst;
        backend->native_release=gf_draw_release;
    }
    v2.check=ram_draw_check;
    home_image=state.head[0];
    backend->enter=enter_home;
    backend->query=query_palette;
    setup(width*height);
    provider.apply_palette=gf_draw_ops.palette;
    struct gfx2_adapter *adapter=gfx2_active();
    adapter->ctx=&gf_v2_inst;
    v2.caps(adapter->ctx,&adapter->caps);
    provider.scan_pool=GFX2_POOL_VRAM;
    provider.stop_before_detach=1;
    u32 base,size,phys;
    check(!v2.heap_range(adapter->ctx,&base,&size,&phys) &&
          !gfx2_heap_init(&adapter->heap,base,size),"GF heap");
    kmemset(scan,0x93,sizeof(scan));
}

#ifdef MODE_LAYERS
void __cdecl kprintf(u8 attr, const char *fmt, ...) {}
static int wait_clock(void *p, u32 us) { return 0; }
static i32 admission(void *p, bool open) { return 0; }
static i32 failed_tx(void *p, i32 rc, u32 dl) { __builtin_trap(); }
static unsigned head_masks;
i32 gf4_heads_apply(struct gf4_ctx *c, u32 mask)
{
    head_masks = 10 * head_masks + mask;
    c->ch->heads = mask;
    return 0;
}

/* Only internal TMDS is present. No rollback or TV encoder in this case. */
i32 gf4_tv_dpms(struct gf4_ctx *c,const struct gf4_route *r,enum gf4_dpms m,u32 dl)
{ __builtin_trap(); }
i32 gf4_tv_load(struct gf4_ctx *c,const struct gf4_route *r,const struct gfinit_mode *m,u32 dl)
{ __builtin_trap(); }
static struct gf_display_context legacy;
static i32 script(void *p,const struct gf4_route *r,u32 khz,u32 dl) { return 0; }
#ifndef GF_HANDOFF
i32 gf4_lut_load(struct gf4_ctx *c,u8 head) { return 0; }
#endif
i32 gf4_pll_calc(const struct gf4_mode *m,const struct gf4_route *r,
                 const struct gfinit_mode_saved *s,const struct gfinit_pll_limits *l,
                 struct gfinit_mode *out) { return 0; }
i32 gf4_pllsel_calc(const struct gf4_head_image h[GF4_HEADS],u32 *out) { *out=0; return 0; }
static int gf_power(unsigned step)
{
    return state.head[0].dpms==(step ? GF4_ON : GF4_OFF) && channel.heads==(step ? 3 : 2);
}

static void mode_layers(struct gfx2_adapter *a, u32 raw, u32 candidate)
{
    static const struct gf4_links links={.admission=admission,.failed=failed_tx};
    static const struct gf4_exec_ops exec={.tmds_script=script};
    display.exec=&exec;
    display.legacy=&legacy;
    display.limits_valid[0]=display.limits_valid[1]=true;
    for (unsigned i=0;i<state.nmodes;++i) {
        struct gf4_mode *m=&state.modes[i];
        m->pitch=m->t.hd;
        m->t.hs=656; m->t.he=752; m->t.vs=42; m->t.ve=44; m->t.vt=77;
    }
    slot=&scan_ops;
    display.links=&links;
    display.epoch=channel.epoch;
    display.reusable=true;
    foundation.io.read=cursor_read;
    foundation.io.write=cursor_write;
    foundation.io.timing.wait_us=wait_clock;
    u32 small, draw, white=0xffffff;
    struct gfx2_binding *b=&a->head[0].binding;
    struct layer_head *old=b->layers;
    routes[1].head_mask |= 1;
    check(gfx2_mode_set(0,0,1,HEAD1_MODE,candidate)==OS32_ERR_INVAL,"GF wrong connector");
    routes[1].head_mask &= ~1u;
    check(!gfx2_mode_set(0,1,2,HEAD1_MODE,candidate) &&
          !gfx2_screen_surface(0,1,GFX2_ROLE_DRAW,&draw) &&
          !gfx2_surface_create(0,512,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&small),
          "GF second scan");
    struct layer_head *other=a->head[1].binding.layers;
    u32 sibling=scan_start[1];
    check(sibling && sibling==state.head[1].front.off,"GF sibling scan register");
    second_row=scan+sibling;
    check(exchange_row(0,small,0,0,scan,packed_pixel,1,2),"GF exchange");
    head_masks=0;
    power_ready=gf_power;
    check(!gfx2_palette_apply(0,7,1,&white) && !edge_video(old,(GXRect){511,1,2,1}) &&
          mode_entry(0,small,1) && state.head[0].dpms==GF4_ON && head_masks==23,"GF power");
    refuse_base=1;
    reevaluations=0;
    check(gfx2_mode_set(0,0,1,4,small)==OS32_ERR_NOSPC && !reevaluations &&
          b->layers==old && !scan_start[0] && scan[pitch+512]==7,"GF allocation");
    refuse_base=0;
    check(!gfx2_mode_set(0,0,1,4,small) && reevaluations==1 && reevaluated==b->layers &&
          b->layers!=old && b->layers->current[0].box.w==1 &&
          scan[scan_start[0]+state.head[0].front.pitch+511]==7,"GF shrink");
    u32 start=scan_start[0];
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&draw), "GF small DRAW");
    u8 data[]={5,6};
    submit((GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=draw,.dw=2,.dh=1,.pitch=2,.data=(uptr)data});
    check(!gfx2_present_draw(0,0,0,0,1,1), "GF partial before flip");
    unsigned before=emits;
    check(gfx2_flip(0,0,raw,0,1)==OS32_ERR_BUSY && emits==before && scan_start[0]==start &&
          !a->head[0].pend_sid && b->dirty[0]==0x40 && scan[start]==5 &&
          scan[start+state.head[0].front.pitch+511]==7,"GF bound flip");
    check(!gfx2_mode_set(0,0,1,1,raw) && reevaluations==2 && reevaluated==b->layers &&
          b->layers->current[0].box.w==2 && scan[pitch+512]==7 &&
          a->head[1].binding.layers==other && scan_start[1]==sibling &&
          display.cursor_layer[1]==other && a->head[1].scan_sid==candidate,"GF expand");
    passed();
}
#endif

static unsigned shutdown_step;
static int (*saved_stop)(void *);
static void observe_shutdown(void)
{
    check(!shutdown_step && devres_current(), "GF shutdown while held");
    shutdown_step = 1;
    shutdown();
}
static int observe_stop(void *ctx)
{
    check(shutdown_step == 1 && devres_current(), "GF stop after shutdown");
    shutdown_step = 2;
    return saved_stop(ctx);
}

void _start(void)
{
    setup_gf_display();
    struct gfx2_adapter *adapter=gfx2_active();
    GFX2_ConnectorInfo conn;
    u8 edid[128], sentinel[128];
    kmemset(edid,0x93,sizeof(edid)); kmemcpy(sentinel,edid,sizeof(edid));
    check(!gfx2_connector_info(0,0,&conn) && conn.edid_blocks==2 && conn.monitor_name[0]=='A' && !conn.monitor_name[1],"GF EDID base");
    fail_ddc=1;
    for (int i=0;i<2;++i)
        check(gfx2_connector_edid(0,0,1,edid)==OS32_ERR_IO && !memcmp(edid,sentinel,128),"GF EDID fault");
    fail_ddc=0; extensions=0;
    check(gfx2_connector_edid(0,0,1,edid)==OS32_ERR_INVAL && !memcmp(edid,sentinel,128) &&
          block_reads==2,"GF EDID replaced");
    GFX2_ModeInfo listed;
    for (unsigned h=0; h<2; ++h)
        check(gfx2_mode_count(0,h,GFX2_FMT_INDEX8)==(h ? 1 : 2) &&
              !gfx2_mode_get(0,h,GFX2_FMT_INDEX8,0,&listed) &&
              listed.id==(h ? HEAD1_MODE : 1) && listed.reserved==GFX2_POOL_VRAM &&
              gfx2_mode_get(0,h,GFX2_FMT_INDEX8,h ? 1 : 2,&listed)==OS32_ERR_INVAL,"GF modes");
    GFX2_HeadInfo info;
    check(!gfx2_head_info(0,1,&info) && !info.attached && !info.mode_id &&
          !info.scanout_sid,"GF head disabled info");
    u32 d=0, unused;
    check(!draw_pages && gfx2_screen_surface(0,1,GFX2_ROLE_DRAW,&unused)==OS32_ERR_NOSYS,
          "GF disabled head");
    if (RECOVERY>=9 && RECOVERY<=11) palette_session(width,height);
    if (RECOVERY == 0) {
        /* Model an uploaded raw image before the first DRAW. */
        foundation.io.read = cursor_read;
        foundation.io.write = cursor_write;
        display.epoch = channel.epoch;
        display.reusable = true;
        state.head[0].cursor_valid = true;
        check(!gfx2_cursor_show(0,0,1) && (cursor_ctl & 1), "GF raw show");
    }
    capacity=0;
    check(gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&d)==OS32_ERR_NOSPC && !d,"GF bind NOSPC");
    capacity=sizeof(scratch)/PAGE_SIZE;
    if (RECOVERY == 0) check(cursor_ctl & 1, "GF raw before commit");
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&d),"GF bind");
    if (RECOVERY == 0) check(!(cursor_ctl & 1), "GF raw hide");
    u8 data[6]={0x34,0x56,0,0,0x78,0x9a}, got[6];
    GFX2_Op get={.op=GFX2_OP_READBACK,.src=d,.sx=3,.sy=1,.sw=2,.sh=2,.pitch=4,.data=(uptr)got};
    kmemset(got,0x83,sizeof(got));
    submit(get);
    check(!got[0] && !got[1] && got[2]==0x83 && !got[4] && !got[5],"GF zero DRAW");
    GFX2_Op put={.op=GFX2_OP_HOSTDATA,.dst=d,.dx=3,.dy=1,.dw=2,.dh=2,.pitch=4,.data=(uptr)data};
    submit(put);
    put.dx=12; submit(put);
    submit(get);
    check(got[0]==data[0] && got[1]==data[1] && got[2]==0x83 && got[4]==data[4] &&
          got[5]==data[5],"GF readback");
    for (int i=0;i<pitch*height;++i) check(scan[i]==0x93,"GF front before present");
    for (int pass=0;pass<2;++pass) {
        struct layer_head *layers = gfx2_active()->head[0].binding.layers;
        check(!gfx2_present_draw(0,0,pass ? 12 : 3,1,2,2),"GF present");
        if (!white_overlay(layers,3,1,scan+pitch+3)) check(0,"GF video");
        for (int y=0;y<height;++y) for (int x=0;x<pitch;++x) {
            int dx=(pass && x>=12) ? x-12 : x-3;
            u8 expected=(y==1 || y==2) && dx>=0 && dx<2 ? data[(y-1)*4+dx] : 0x93;
            check(scan[y*pitch+x]==expected,"GF dirty intersections");
        }
    }
    drawing(d,pitch);
    u32 candidate, second, raw;
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&raw),"GF home sid");
    check(!gfx2_surface_create(0,width,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,
                               GFX2_USE_SCANOUT,&candidate),"GF scan candidate");
#ifdef MODE_LAYERS
    if (RECOVERY==13) mode_layers(adapter,raw,candidate);
#endif
    if (RECOVERY==1 || RECOVERY==2 || RECOVERY==8) recovery(d,candidate);
    u32 generation=adapter->gen, color=0x127ffe;
    check(!gfx2_palette_apply(0,43,1,&color),"GF palette setup");
    if (RECOVERY==3) {
        u32 old_start=scan_start[0];
        fail_lut=0;
        check(gfx2_mode_set(0,0,1,1,candidate)==OS32_ERR_IO && adapter->state==GFX2_AD_LOST &&
              adapter->gen==generation+1,"GF mode LUT fault");
        int error;
        const struct gfx2_surf *target=gfx2_surf_get(candidate,owner,&error);
        check(target && failed_lut_start==target->gpu_off && failed_lut_start!=old_start &&
              scan_start[0]==old_start && state.head[0].front.off==old_start &&
              !target->scan_ref && !gf_v2_inst.head[0].scan_sid && !gf_v2_inst.home.valid,
              "GF mode LUT scan restored");
        check(gfx2_pal[43]==color && !memcmp(gf_v2_inst.pal+129,(u8[]){0x12,0x7f,0xfe},3),
              "GF mode LUT shadow");
        passed();
    }
    if (RECOVERY==5 || RECOVERY==6) {
        unsigned cpp=RECOVERY==5 ? 2 : 4, fmt=RECOVERY==5 ? GFX2_FMT_RGB565 : GFX2_FMT_XRGB8888;
        u32 target;
        check(!gfx2_surface_create(0,width,height,fmt,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&target) &&
              !gfx2_mode_set(0,0,1,fmt,target),"GF truecolor mode");
        GFX2_SessionInfo session;
        check(!gfx2_session_info(0,&session) && !session.colors &&
              gfx2_palette_apply(0,43,1,&color)==OS32_ERR_NOSYS,"GF no indexed head");
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&second),"GF truecolor bind");
        GFX2_SurfaceDesc desc;
        check(!gfx2_surface_desc(second,&desc) && desc.pitch==cpp*width,"GF truecolor pitch");
        /* These two disjoint uploads exercise the M2MF display model. */
        enum { band_width=256, rows=32 };
        static u8 pixels[band_width*rows*4], result[sizeof(pixels)];
        unsigned rowbytes=band_width*cpp, bytes=rowbytes*rows;
        for (unsigned i=0;i<bytes;++i) pixels[i]=(u8)(3+17*i);
        for (int x=2;x<=302;x+=300)
            submit((GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=second,.dx=x,.dw=band_width,.dh=rows,
                             .pitch=rowbytes,.data=(uptr)pixels});
        const struct gf3_surface *front=&state.head[0].front;
        u8 *line=scan+front->off;
        check(!gfx2_present_draw(0,0,2,0,band_width,rows) && !memcmp(line+2*cpp,pixels,rowbytes) &&
              line[302*cpp]==0x93,"GF truecolor partial");
        submit((GFX2_Op){.op=GFX2_OP_READBACK,.src=second,.sx=302,.sw=band_width,.sh=rows,
                         .pitch=rowbytes,.data=(uptr)result});
        check(!memcmp(result,pixels,bytes) && !gfx2_present_draw(0,0,302,0,band_width,rows),"GF truecolor pending");
        for (int y=0;y<rows;++y) {
            u8 *row=line+y*front->pitch;
            check(!memcmp(row+2*cpp,pixels+y*rowbytes,rowbytes) &&
                  !memcmp(row+302*cpp,pixels+y*rowbytes,rowbytes) &&
                  row[cpp]==0x93 && row[301*cpp]==0x93,"GF truecolor pixels");
        }
        check(!gfx2_mode_set(0,1,2,HEAD1_MODE,candidate) &&
              !memcmp(state.head[1].palette+129,(u8[]){0x12,0x7f,0xfe},3),"GF index head");
        color=0x017fff;
        check(!gfx2_palette_apply(0,43,1,&color) && !gfx2_mode_set(0,0,1,1,raw) &&
              !memcmp(state.head[0].palette,state.head[1].palette,768) &&
              !gfx2_session_info(0,&session) && session.colors==256,"GF palette home");
        passed();
    }
    if (RECOVERY==7) {
        u32 alternate, child, parent_draw;
        check(!gfx2_surface_create(0,512,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&alternate) &&
              !gfx2_mode_set(0,0,1,4,alternate) && !gfx2_mode_set(0,1,2,HEAD1_MODE,candidate) &&
              !adapter->head[1].binding.alias &&
              !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&parent_draw),"GF nondefault parent");
        static u8 image[512*height];
        for (unsigned i=0;i<sizeof(image);++i) image[i]=i*3+1;
        submit((GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=parent_draw,.dw=512,.dh=height,
                         .pitch=512,.data=(uptr)image});
        check(!gfx2_present_draw(0,0,0,0,512,height),"GF parent front");
        int error;
        struct gfx2_surf *saved=gfx2_surf_get(candidate,owner,&error);
        check(saved && saved->scan_ref,"GF parent scan reference");
        unsigned refs=saved->scan_ref;
        check(!enter_child() && !gfx2_surface_create(0,width,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,
              GFX2_USE_SCANOUT,&child) && !gfx2_mode_set(0,0,1,1,child),"GF child mode");
        u32 changed=0x1947ef;
        check(!gfx2_palette_apply(0,43,1,&changed) && !gfx2_display_leave(0) &&
              gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1,"GF nondefault resume");
        appslot_gfx_owner_exit(APP_ID_MIN);
        owner=APP_ID_SHELL;
        appslot_switch_to(owner);
        check(!gfx2_head_info(0,1,&info) && info.scanout_sid==candidate && saved->scan_ref==refs &&
              !adapter->head[1].binding.alias && state.head[0].mode.id==4 &&
              !gfx2_palette_get(0,43,1,&changed) && changed==color,"GF parent restored state");
        for (int y=0;y<height;++y)
            check(!memcmp(scan+state.head[0].front.off+y*state.head[0].front.pitch,
                          image+512*y,512),"GF parent restored image");
        passed();
    }
    u32 raw_ids[2];
    GFX2_SurfaceDesc raw_desc[2];
    const u32 roles[]={GFX2_ROLE_CLIENT,GFX2_ROLE_DISPLAY};
    for (unsigned i=0;i<2;++i)
        check(!gfx2_screen_surface(0,0,roles[i],raw_ids+i) &&
              !gfx2_surface_desc(raw_ids[i],raw_desc+i),"GF raw before");
    check(!gfx2_mode_set(0,1,2,HEAD1_MODE,candidate) &&
          !gfx2_screen_surface(0,1,GFX2_ROLE_DRAW,&second) && second!=d,"GF second head");
    check(!memcmp(state.head[1].palette,state.head[0].palette,sizeof(state.head[0].palette)),
          "GF index head");
    check(gfx2_screen_surface(0,1,GFX2_ROLE_DISPLAY,&unused)==OS32_ERR_INVAL &&
          gfx2_screen_surface(0,1,GFX2_ROLE_CLIENT,&unused)==OS32_ERR_INVAL,"GF raw roles");
    check(!gfx2_head_info(0,1,&info) && info.attached && info.scanout_sid==candidate &&
          gfx2_present(0,1,0,0,1,1)==OS32_ERR_BUSY &&
          gfx2_flip(0,1,second,0,1)==OS32_ERR_INVAL &&
          gfx2_flip(0,1,candidate,0,1)==OS32_ERR_BUSY,"GF head roles");
    struct gfx2_binding *first = &adapter->head[0].binding;
    check(display.cursor_layer[0] == first->layers &&
          display.cursor_layer[1] == adapter->head[1].binding.layers, "GF cursor heads");
    unsigned offset = (width+7)/8 + 3;
    put.dx=25; submit(put);
    u8 dirty = first->dirty[offset];
    put.dst=second; put.dx=24; submit(put);
    check(!gfx2_present_draw(0,1,24,1,2,2),"GF second present");
    const struct gf3_surface *other=&state.head[1].front;
    check(other->off && !memcmp(scan+other->off+other->pitch+24,data,2) &&
          !memcmp(scan+other->off+2*other->pitch+24,data+4,2) &&
          scan[pitch+24]==0x93 && !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&unused) &&
          unused==d,"GF independent fronts");
    check((dirty & 0x40) && first->dirty[offset]==dirty &&
          scan[pitch+25]==0x93,
          "GF sibling dirty");

    for (unsigned i=0;i<2;++i) {
        GFX2_SurfaceDesc desc;
        check(!gfx2_screen_surface(0,0,roles[i],&unused) && unused==raw_ids[i] &&
              !gfx2_surface_desc(unused,&desc) && !memcmp(&desc,raw_desc+i,sizeof(desc)),"GF raw after");
    }
    const u32 levels[]={0,0x010101,0x7f7f7f,0x808080,0xfefefe,0xffffff};
    u32 colors[6];
    check(!gfx2_palette_apply(0,70,6,levels) && !gfx2_palette_get(0,70,6,colors) &&
          !memcmp(levels,colors,sizeof(colors)),"GF DAC levels");
    if (RECOVERY==4) {
        u32 updated=0x312456;
        fail_lut=1;
        check(gfx2_palette_apply(0,43,1,&updated)==OS32_ERR_IO,"GF palette fault rc");
        check(adapter->state==GFX2_AD_LOST && adapter->gen==generation+1,"GF palette fault lost");
        check(gfx2_pal[43]==color && !memcmp(gf_v2_inst.pal+129,(u8[]){0x12,0x7f,0xfe},3) &&
              !memcmp(state.head[0].palette+129,(u8[]){0x31,0x24,0x56},3) &&
              gfx2_palette_apply(0,43,1,&updated)==OS32_ERR_IO,"GF palette fault shadow");
        fail_lut=-1;
        unsigned before=lut_calls;
        u32 low=gfx2_pal[3], high=gfx2_pal[43];
        PaletteEntry legacy=palette[3];
        u8 cache[sizeof(gf_v2_inst.pal)], lut[sizeof(state.head[0].palette)];
        kmemcpy(cache,gf_v2_inst.pal,sizeof(cache));
        kmemcpy(lut,state.head[0].palette,sizeof(lut));
        gfx_set_palette_hal(3,7,8,9);
        check(gfx_lease_palette(43,1,(u8[]){1,2,3})==OS32_ERR_IO && lut_calls==before &&
              gfx2_pal[3]==low && gfx2_pal[43]==high && !memcmp(&palette[3],&legacy,sizeof(legacy)) &&
              !memcmp(gf_v2_inst.pal,cache,sizeof(cache)) &&
              !memcmp(state.head[0].palette,lut,sizeof(lut)),"GF palette lost legacy");
        passed();
    }
    restore_parent_draw(data);
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&raw),"GF restored home sid");
    check(gfx2_mode_set(0,0,1,1,candidate)==OS32_ERR_BUSY,"GF sibling scan");
    check(!gfx2_surface_create(0,width,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,
                               GFX2_USE_SCANOUT,&candidate) &&
          !gfx2_mode_set(0,0,1,1,candidate),"GF head zero candidate");
    check(!gfx2_mode_set(0,0,1,1,raw),"GF home mode");
    check(display.cursor_layer[0] && display.cursor_layer[0] == first->layers, "GF cursor rebind");
    check(!state.head[0].front.off && gfx2_surface_desc(d,&(GFX2_SurfaceDesc){0})==OS32_ERR_STALE,
          "GF home restore");
    gui=0;
    saved_stop = v2.stop;
    v2.stop = observe_stop;
    g_backend->shutdown = observe_shutdown;
    check(!gfx2_display_leave(0) && !draw_pages &&
          gfx2_surface_desc(d,&(GFX2_SurfaceDesc){0})==OS32_ERR_STALE,"GF release");
    check(shutdown_step == 2 && !devres_current() && !adapter->head[0].scan_sid &&
          !adapter->head[1].scan_sid, "GF detach and release");
    check(!display.cursor_layer[0] && !display.cursor_layer[1], "GF cursor unbind");
    passed();
}

int ring3_user_range_ok(u32 address,u32 size) { __builtin_trap(); }
int ring3_user_range_writable(u32 address,u32 size) { __builtin_trap(); }
int gfxsync_flush(GfxSyncCtx *ctx) { __builtin_trap(); }
int gfxsync_read_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,u8 *dst,u32 pitch) { __builtin_trap(); }
int gfxsync_write_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,const u8 *src,u32 pitch) { __builtin_trap(); }
u32 paging_pte_flags(u32 va) { return 0; }
int paging_gfx2_map(struct addrspace *as,u32 va,u32 pa,u32 n,u32 flags) { __builtin_trap(); }
int gfx2_gart_pfns(const struct gfx2_surf *s,const u32 **pages,u32 *n) { __builtin_trap(); }
int gf2_fifo_pause(struct gf2_chan *c) { return 0; }
void gf2_fifo_resume(struct gf2_chan *c) {}
int gf2_ramht_add(struct gf2_chan *c,u32 h,u8 e,u32 o,u32 *cookie) { __builtin_trap(); }
