#define GFX2_PC98_LEASE
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "sys/dev/video/geforce/gf_draw_transfer.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/display/api.h"
#include "sys/dev/video/geforce/feature5.h"
#include "sys/kern/mm/pgalloc.h"
struct gf4_ctx;
void gf4_probe_after_route(struct gf4_ctx *c) {}

enum { W=640, H=480, DIRTY_PAGES=(W*H/8+PAGE_SIZE-1)/PAGE_SIZE };
GfxBackend gfx_backend_geforce;
u32 geforce_display_key(void) { return LEDGER_OWNER_FIXED_LAST + 1; }
static struct gf_foundation foundation;
static struct gf2_chan channel = {.f=&foundation};
static struct gf3_ctx accel = {.ch=&channel};
static struct gf4_state state;
static struct gf4_route routes[] = {
    {.type=GF4_TV,.head_mask=1,.or_mask=1},
    {.connector=1,.type=GF4_ANALOG,.head_mask=2,.or_mask=2,.i2c_index=1},
};
static struct gf4_ctx disp = {
    .ch=&channel,.accel=&accel,.state=&state,.routes=routes,.nroutes=2,
};
static struct gf_vram_reservation_node home;
static unsigned points, emits, stops, releases, legacy_palette_calls;
static u8 initial[VIDEO_PALETTE_BYTES], staging[GF3_STAGING_BYTES];
static int set_mode(struct gf4_ctx *c, const struct gf4_route *r, u32 id,
                    const struct gf3_surface *front, const u8 *palette, u32 dl)
{
    if (!id || id > state.nmodes || state.mode_connector[id-1] != r->connector ||
        (c->state->head[1-r->head].route.or_mask & r->or_mask)) pc98_host_exit(6);
    c->state->head[r->head].enabled = true;
    c->state->head[r->head].mode = state.modes[id-1];
    c->state->head[r->head].route = *r;
    c->state->head[r->head].front = *front;
    return palette ? gf4_palette_set(c,r->head,0,256,palette) : 0;
}
static const struct gf4_test_ops display_ops = {.ctx=&disp,.set_mode=set_mode,.cursor_show=gf4_cursor_show};
static const struct gf4_test_ops *slot=&display_ops;
static int point(void *ctx) { ++points; return 0; }
static struct geforce_platform platform = {.point=point};
static const GeforceModuleContext context = {.backend=&gfx_backend_geforce,.platform=&platform,
    .display_out=&slot,.height=&gfx_current_height,.flip=&gfx_flip_enabled,
    .page=&gfx_display_page,.counters=&gfx_counters};
#ifndef VIDEO_CAPS_TEST
const GeforceModuleContext *geforce_context=&context;
#endif
static struct video_device device;
int geforce_pc98_safe(void) { return 1; }
int con_dual_cfg(void) { return 0; }
int gf_direct_ok(void) { return ROUTE_CASE>=4; }
static int fill(int x,int y,int w,int h,u8 v) { pc98_host_exit(3); }
static int blit(int x,int y,int sx,int sy,int w,int h) { pc98_host_exit(3); }
static int rop(int x,int y,int w,int h,u8 v,u8 r) { pc98_host_exit(3); }
static int put(int x,int y,int w,int h,const u8 *p,u32 n,int k) { pc98_host_exit(3); }
static int get(int x,int y,int w,int h,u8 *p,u32 n) { pc98_host_exit(3); }
const GfxDirectOps gf_direct_ops = {.fill_rect=fill,.blit=blit,.fill_rop=rop,.put=put,.get=get};
void gf_hook_scan_bind(bool active,const struct gf3_surface *s) {}
int gf_foundation_stop(struct gf_foundation *f) { pc98_host_exit(3); }
i32 gf5_service_poll(struct gf5 *f) { pc98_host_exit(3); }
void gf_irq_snapshot(struct gf_foundation *f,struct gf_irq_stats *s) { pc98_host_exit(3); }
int gf4_ddc_probe(struct gf4_ctx *c,u8 bus,u32 dl) { return GF4_EDDC; }
i32 gf4_flip_complete(struct gf4_ctx *c,u8 h,u32 dl) { pc98_host_exit(3); }
int gf2_fault_check(struct gf2_chan *c) { return 0; }
int gf2_fence_poll(struct gf2_chan *c,struct gf2_fence f,int *done) { if (ROUTE_CASE<4) pc98_host_exit(3); *done=0; return 0; }
static u32 waited, fills, blits, fill_dst;
int gf2_fence_wait(struct gf2_chan *c,struct gf2_fence f,u32 dl) { waited=f.seq; return 0; }
int gf2_fence_emit(struct gf2_chan *c,struct gf2_fence *f,u32 dl) { *f=(struct gf2_fence){1,++c->seq}; return 0; }
int gf2_emit(struct gf2_chan *c,u8 sub,u16 method,bool ni,const u32 *data,u16 n,u32 dl)
{
    static u32 src, dst, sp, dp, color;
    static bool download;
    ++emits;
    if (ROUTE_CASE==4 && sub==GF3_SUBC_SURFACE2D && method==0x300 && n==4) {
        if (data[0]!=1) pc98_host_exit(3);
        sp=data[1]&0xffff; dp=data[1]>>16; src=data[2]; dst=data[3];
    }
    if (ROUTE_CASE==4 && sub==GF3_SUBC_GDI && method==0x3fc) color=data[0];
    bool fill=sub==GF3_SUBC_GDI && method==0x400 && n==2;
    bool copy=sub==GF3_SUBC_BLIT && method==0x300 && n==3;
    if (ROUTE_CASE==4 && (fill || copy)) {
        u32 w=fill ? data[1]>>16 : data[2]&0xffff, h=fill ? data[1]&0xffff : data[2]>>16;
        u32 x=fill ? data[0]>>16 : data[1]&0xffff, y=fill ? data[0]&0xffff : data[1]>>16;
        for (u32 i=0;i<h;++i) {
            u32 to=dst+(y+i)*dp+x, from=src+((data[0]>>16)+i)*sp+(data[0]&0xffff);
            if (to>sizeof(gf_bar1)-w || (copy && from>sizeof(gf_bar1)-w)) pc98_host_exit(3);
            if (fill) kmemset(gf_bar1+to,color,w);
            else kmemcpy(gf_bar1+to,gf_bar1+from,w);
        }
        if (fill) { ++fills; fill_dst=dst; }
        else ++blits;
    }
    if (ROUTE_CASE==4 && (sub==GF3_SUBC_SURFACE2D || sub==GF3_SUBC_MISC ||
                          sub==GF3_SUBC_GDI || sub==GF3_SUBC_BLIT)) return 0;
    if (sub!=GF3_SUBC_M2MF) pc98_host_exit(3);
    if (method==0x184) {
        if (n!=2) pc98_host_exit(3);
        download=ROUTE_CASE==4 && data[0]==GF3_HANDLE_VRAM_DMA && data[1]==GF3_HANDLE_PCI_DMA;
        if (!download && (data[0]!=GF3_HANDLE_PCI_DMA || data[1]!=GF3_HANDLE_VRAM_DMA))
            pc98_host_exit(3);
    }
    if (method==0x30c) {
        if (n<6) pc98_host_exit(3);
        for (u32 y=0;y<data[5];++y) {
            u32 a=data[0]+y*data[2], b=data[1]+y*data[3], size=data[4];
            u32 pci=download ? b : a, off=download ? a : b;
            if (pci>sizeof(staging) || size>sizeof(staging)-pci ||
                off>sizeof(gf_bar1) || size>sizeof(gf_bar1)-off) pc98_host_exit(3);
            if (download) kmemcpy(staging+pci,gf_bar1+off,size);
            else kmemcpy(gf_bar1+off,staging+pci,size);
        }
    }
    return 0;
}
int gf2_kick(struct gf2_chan *c) { if (ROUTE_CASE<4) pc98_host_exit(3); return 0; }
int gf2_fifo_pause(struct gf2_chan *c) { pc98_host_exit(3); }
void gf2_fifo_resume(struct gf2_chan *c) { pc98_host_exit(3); }
int gf2_ramht_add(struct gf2_chan *c,u32 h,u8 e,u32 o,u32 *cookie) { pc98_host_exit(3); }
i32 gf4_palette_set(struct gf4_ctx *c,u8 h,u32 first,u32 n,const u8 *v)
{ kmemcpy(state.head[h].palette+3*first,v,3*n); return 0; }
static int clock_us(void *ctx,u32 *now) { *now=1; return 0; }
int video_mode_info(struct video_device *d,u32 index,struct video_mode *m)
{ *m=(struct video_mode){1,W,H,W,GFX_FMT_PACKED8,8,25175}; return 0; }
int video_framebuffer(struct video_device *d,struct video_fb *f)
{ *f=(struct video_fb){(u32)gf_bar1,W*H,W,GFX_FMT_PACKED8}; return 0; }
int video_start(struct video_device *d,u32 id,const u8 *rgb)
{
    state.head[0].front=(struct gf3_surface){.bytes=W*H,.width=W,.height=H,.pitch=W,.fmt=GF3_INDEX8,
        .reservation_id=home.value.reservation_id,.generation=home.value.generation};
    state.head[0].mode=state.modes[0]; state.head[0].route=routes[0]; state.head[0].enabled=true;
    kmemcpy(initial,rgb,sizeof(initial));
    return gf4_palette_set(&disp,0,0,256,rgb);
}
int video_stop(struct video_device *d) { pc98_host_exit(3); }
int video_palette(struct video_device *d,u32 first,u32 count,const u8 *rgb)
{ ++legacy_palette_calls; return gf4_palette_set(&disp,0,first,count,rgb); }
static int stop(void) { ++stops; stop_step=++route_step; return ROUTE_CASE==1 || ROUTE_CASE==2 ? -1 : 0; }
void __real_gf_draw_release(void *);
void __wrap_gf_draw_release(void *ctx) { ++releases; __real_gf_draw_release(ctx); }
#ifndef VIDEO_CAPS_TEST
static void setup(void)
{
    pc98_base_init();
    platform.bar0_phys=(u32)gf_bar0;
    platform.display_va=(volatile u8 *)gf_bar1; platform.bar0_va=(volatile u8 *)gf_bar0;
    platform.display_phys=(u32)gf_bar1;
    foundation.io.timing.clock_us=clock_us;
    channel.state=GF2_RUN; channel.epoch=1; accel.epoch=1; accel.ready=true;
    channel.staging_live=true; channel.staging.va=staging; channel.staging.size=sizeof(staging);
    disp.ready=disp.accepting=true; gf_v2_inst.gart.epoch=1;
    channel.B=foundation.imem.vram_bytes=sizeof(gf_bar1);
    if (gf_vram_registry_init(&channel) || gf_vram_reserve(&channel,&home,0,W*H,&home)) pc98_host_exit(1);
    state.nmodes=3; state.modes[0]=(struct gf4_mode){.id=1,.fmt=GF3_INDEX8,
        .t={.hd=W,.vd=H,.ht=800,.vt=525,.khz=25175}};
    state.modes[1]=state.modes[0];
    state.modes[1].id=2;
    state.modes[2]=state.modes[0];
    state.modes[2].id=3;
    state.modes[2].t.hd=320;
    state.modes[2].t.vd=200;
    state.modes[2].fmt=GF3_RGB565;
    state.mode_connector[1]=routes[1].connector;
    ledger_surfaces[5]=(struct ledger_surface){.first=(u32)gf_client/PAGE_SIZE,.npages=W*H/PAGE_SIZE,
        .gen=1,.width=W,.height=H,.pitch=W,.format=GFX_BB_PACKED8,.planes=1,.owner=LEDGER_OWNER_BOOT,
        .backend=LEDGER_SF_GEFORCE,.role=LEDGER_ROLE_CLIENT,.backing=LEDGER_SB_RAM,.perm_max=LEDGER_PERM_RW};
    ledger_surfaces[6]=ledger_surfaces[5];
    ledger_surfaces[6].first=(u32)gf_bar1/PAGE_SIZE;
    ledger_surfaces[6].role=LEDGER_ROLE_DISPLAY;
    ledger_surfaces[6].backing=LEDGER_SB_VRAM;
    gfx_backend_geforce=geforce_backend_ops;
    gfx_set_backend_pref(LEDGER_SF_GEFORCE);
    geforce_backend_bind(&device,geforce_pc98_safe,point,0);
    geforce_backend_stop_bind(stop);
    gui=ROUTE_CASE>=4;
}
static void submit(u32 a, u32 gen, GFX2_Op op)
{
    u32 done, fence;
    if (gfx2_submit(a,&op,1,gen,&done,&fence) || done!=1) pc98_host_exit(2);
}
static unsigned reservations(void)
{
    unsigned count=0;
    u32 cursor=0;
    struct gf_vram_reservation record;
    int rc;
    while ((rc=gf_vram_next(&channel,&cursor,&record))==1) ++count;
    if (rc) pc98_host_exit(9);
    return count;
}
static void pixel(u32 a,u32 gen,u32 d)
{
    u8 value=0xea;
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=d,.dx=4,.dw=1,.dh=1,
        .pitch=1,.data=(u32)&value});
    if (gfx2_present_draw(a,0,4,0,1,1) || gf_bar1[4]!=value || gf_bar1[5]) pc98_host_exit(2);
}
static void legacy(u32 a,u32 gen,u32 d,struct gfx_kernel_fb *fb)
{
    u8 mask=0xa0;
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_MONO,.dst=d,.dx=8,.dw=4,.dh=1,.fg={0xb3,0},
        .bg={0,GFX2_CX_TRANSPARENT},.pitch=1,.data=(u32)&mask});
    fb->planes[0][9]=0x57;
    gfx_present_rect(9,0,1,1);
    if (gf_bar1[9]!=0x57 || gf_bar1[8]) pc98_host_exit(5);
    if (gfx2_present_draw(a,0,8,0,3,1) || gf_bar1[8]!=0xb3 || gf_bar1[9]!=0x57 ||
        gf_bar1[10]!=0xb3 || gf_bar1[11]) pc98_host_exit(5);
    u8 got=0xff;
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_READBACK,.src=d,.sx=9,.sw=1,.sh=1,.pitch=1,.data=(u32)&got});
    if (got) pc98_host_exit(5);
    u32 raw,client_sid,pitch,scan,color;
    void *address;
    if (gfx2_screen_surface(a,0,GFX2_ROLE_DISPLAY,&raw) ||
        gfx2_screen_surface(a,0,GFX2_ROLE_CLIENT,&client_sid) ||
        gfx2_lock(d,0,&address,&pitch)!=OS32_ERR_NOSYS ||
        gfx2_present(a,0,3,0,1,1)!=OS32_ERR_BUSY ||
        gfx2_lock(raw,0,&address,&pitch)!=OS32_ERR_INVAL ||
        gfx2_lock(client_sid,0,&address,&pitch)!=OS32_ERR_INVAL) pc98_host_exit(2);
    gfx_set_palette_hal(7,1,5,9);
    if (gfx2_palette_get(a,7,1,&color) || color!=0x115599 ||
        gfx2_surface_create(a,W,H,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&scan) ||
        gfx2_mode_set(a,1,2,2,scan) || memcmp(state.head[1].palette,state.head[0].palette,768) ||
        gfx2_surface_create(a,W,H,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&scan) ||
        gfx2_mode_set(a,0,1,1,scan) || gfx2_mode_set(a,0,1,1,raw) ||
        memcmp(state.head[0].palette+21,(u8[]){17,85,153},3) ||
        gfx2_palette_get(a,7,1,&color) || color!=0x115599) pc98_host_exit(6);
    u32 target;
    for (unsigned mixed=0;mixed<2;++mixed) {
        if (mixed && (gfx2_surface_create(a,320,200,GFX2_FMT_RGB565,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&target) ||
                      gfx2_mode_set(a,0,1,3,target))) pc98_host_exit(10);
        u8 red=mixed ? 9 : 3;
        gfx_set_palette_hal(3,red,0,0);
        if (gfx_lease_palette(20,1,(u8[]){0,red,0})) pc98_host_exit(10);
        for (unsigned h=0;h<2;++h) {
            u8 level=(mixed && !h ? 3 : red)*17;
            if (memcmp(state.head[h].palette+9,(u8[]){level,0,0},3) ||
                memcmp(state.head[h].palette+60,(u8[]){0,level,0},3)) pc98_host_exit(10);
        }
        if (gfx2_palette_get(a,3,1,&color) || color!=((u32)red*17<<16) ||
            gfx2_palette_get(a,20,1,&color) || color!=((u32)red*17<<8) ||
            legacy_palette_calls || stops || gfx2_active()->v1!=&gfx_backend_geforce ||
            gfx2_active()->gen!=gen || gfx2_active()->state!=GFX2_AD_OK) pc98_host_exit(10);
    }
}
static u32 heap_used_blocks(struct gfx2_adapter *a)
{
    struct gfx2_heap *h=&a->heap;
    u32 n=0;
    for (u32 i=0;i<h->n;++i) n+=h->blk[i].used;
    return n;
}

static u32 bind_direct(u32 a,u32 gen,u32 head)
{
    static u8 pixels[W*H];
    struct gfx2_adapter *adapter=gfx2_active();
    unsigned pages_before=next_page, reserved=reservations(), used=heap_used_blocks(adapter), before=fills;
    GFX2_SurfaceDesc desc;
    u32 d;
    if (gfx2_screen_surface(a,head,GFX2_ROLE_DRAW,&d) || gfx2_surface_desc(d,&desc) ||
        desc.pool!=GFX2_POOL_VRAM || desc.gpu_off!=fill_dst || desc.pitch!=W || desc.bytes!=W*H ||
        next_page!=pages_before+DIRTY_PAGES || reservations()!=reserved+1 || heap_used_blocks(adapter)!=used+1 ||
        fills!=before+1 || waited!=channel.seq) pc98_host_exit(9);
    kmemset(pixels,0xfe,sizeof(pixels));
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_READBACK,.src=d,.sw=W,.sh=H,.pitch=W,.data=(u32)pixels});
    for (u32 i=0;i<sizeof(pixels);++i) if (pixels[i]) pc98_host_exit(9);
    return d;
}

static void draw_put(u32 a,u32 gen,u32 d,u32 x,u8 value)
{
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=d,.dx=x,.dy=1,.dw=1,.dh=1,
        .pitch=1,.data=(u32)&value});
}

static void retry_home(u32 a,u32 gen,u32 d)
{
    struct gf3_surface *front=&state.head[0].front;
    draw_put(a,gen,d,3,0xc5);
    u32 before=blits;
    front->pitch=W+4;
    if (gfx2_present_draw(a,0,3,1,1,1)!=OS32_ERR_NOSYS) pc98_host_exit(13);
    front->height=H-4;
    fail_heap_alloc=heap_allocs+1;
    if (gfx2_present_draw(a,0,3,1,1,1)!=OS32_ERR_NOSPC) pc98_host_exit(13);
    channel.staging_live=false;
    if (gfx2_present_draw(a,0,3,1,1,1)!=OS32_ERR_NOSPC || gf_bar1[W+7]) pc98_host_exit(13);
    channel.staging_live=true;
    if (gfx2_present_draw(a,0,3,1,1,1) || gf_bar1[W+7]!=0xc5 ||
        blits!=before || gfx2_active()->state!=GFX2_AD_OK) pc98_host_exit(13);
    front->pitch=W;
    front->height=H;
}

static int read_error;
int __real_gf_draw_rows(const struct gfx2_surf *, bool, struct gf3_rect, struct gf3_ram *);
int __wrap_gf_draw_rows(const struct gfx2_surf *draw, bool write, struct gf3_rect r, struct gf3_ram *band)
{
    if (!write && read_error) return read_error;
    return __real_gf_draw_rows(draw, write, r, band);
}

static void direct(u32 a,u32 gen)
{
    kmemset(gf_bar1+W*H,0xa5,sizeof(gf_bar1)-W*H);
    u32 d[2], scan;
    d[0]=bind_direct(a,gen,0);
    retry_home(a,gen,d[0]);
    if (gfx2_surface_create(a,W,H,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&scan) ||
        gfx2_mode_set(a,1,2,2,scan)) pc98_host_exit(11);
    d[1]=bind_direct(a,gen,1);
    u8 *p[2]={gf_bar1,gf_bar1+state.head[1].front.off};
    kmemset(p[1],0,W*H);
    for (u32 h=0;h<2;++h) {
        draw_put(a,gen,d[h],8,0x21+h);
        draw_put(a,gen,d[h],12,0x31+h);
    }
    for (u32 h=0;h<2;++h) {
        u8 got[5]={0};
        u32 before=blits;
        if (gfx2_present_draw(a,h,8,1,1,1) || blits!=before+1 ||
            p[h][W+8]!=0x21+h || p[1-h][W+8]!=(h ? 0x21 : 0) ||
            p[h][W+12] || p[1-h][W+12]) pc98_host_exit(11);
        submit(a,gen,(GFX2_Op){.op=GFX2_OP_READBACK,.src=d[h],.sx=8,.sy=1,.sw=5,.sh=1,
            .pitch=5,.data=(u32)got});
        if (got[0]!=0x21+h || got[4]!=0x31+h) pc98_host_exit(11);
    }
    /* Apply only the physical switch. A public mode_set also rebinds DRAW. */
    struct gfx2_adapter *adapter=gfx2_active();
    struct gfx2_caller caller;
    GFX2_ModeInfo mode;
    int rc;
    if (gfx2_surface_create(a,W,H,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&scan) ||
        gfx2_caller_get(&caller) || gfx2_mode_find(adapter,0,1,&mode)) pc98_host_exit(11);
    struct gfx2_surf *s=gfx2_surf_get(scan,caller.owner,&rc);
    if (!s || gfx2_mode_apply(adapter,0,1,&mode,s)) pc98_host_exit(11);
    u32 before=blits;
    if (gfx2_present_draw(a,0,12,1,1,1) || blits!=before+1 ||
        gf_bar1[s->gpu_off+W+12]!=0x31 || p[0][W+12] || p[1][W+12]) pc98_host_exit(11);
    if (waited==channel.seq || s->last_write!=adapter->fence.issued ||
        adapter->head[0].binding.backing->last_read!=adapter->fence.issued ||
        gfx2_surf_quiesce(s,GF3_TIMEOUT_US) || waited!=channel.seq) pc98_host_exit(11);
    if (gfx2_head_restore_v1(adapter,0) || state.head[0].front.off) pc98_host_exit(11);
    u32 filled=fills;
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_FILL,.dst=d[0],.rop=GFX2_ROP_PATCOPY,
        .dx=16,.dy=1,.dw=2,.dh=1,.fg={0x6b,0}});
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_COPY,.src=d[0],.dst=d[0],.rop=GFX2_ROP_SRCCOPY,
        .sx=16,.sy=1,.sw=2,.sh=1,.dx=18,.dy=1,.dw=2,.dh=1});
    if (fills!=filled+1 || blits!=before+2 || waited==channel.seq) pc98_host_exit(12);
    u32 prior_wait=waited;
#ifdef READ_FAULT
    read_error = READ_FAULT;
#endif
    if (gfx2_present_draw(a,0,16,1,4,1) || blits!=before+3 || waited!=prior_wait) pc98_host_exit(12);
    for (u32 i=16;i<20;++i)
        if (p[0][W+i]!=0x6b || p[1][W+i]) pc98_host_exit(12);

    /* Leave with an outstanding write, without a present or query in between. */
    submit(a,gen,(GFX2_Op){.op=GFX2_OP_FILL,.dst=d[0],.rop=GFX2_ROP_PATCOPY,
        .dw=1,.dh=1,.fg={0x73,0}});
    if (fills!=filled+2 || waited==channel.seq ||
        gfx2_fence_done(adapter,adapter->fence.issued)) pc98_host_exit(12);
}

void _start(void)
{
    setup();
    u32 a,gen,d=0;
    route_call_active=1;
    int rc=gfx2_display_enter(1,&a,&gen);
    route_call_active=0;
    if (rc || gfx2_active()->v1!=&gfx_backend_geforce) pc98_host_exit(1);
    struct gfx2_adapter *adapter=gfx2_active();
    u32 colors[256];
    if (!memcmp(initial,initial+3*128,3) || !memcmp(initial,initial+3*255,3) ||
        !memcmp(initial+3*128,initial+3*255,3)) pc98_host_exit(4);
    if (gfx2_palette_get(a,0,256,colors)) pc98_host_exit(4);
    for (unsigned i=0;i<256;++i) {
        u8 *p=initial+3*i;
        if (colors[i]!=((u32)p[0]<<16 | (u32)p[1]<<8 | p[2])) pc98_host_exit(4);
    }
    struct gfx_kernel_fb fb;
    if (!ROUTE_CASE) {
        if (gfx_kernel_framebuffer(&fb) || !fb.planes[0]) pc98_host_exit(5);
        fb.planes[0][3]=0x78;
        unsigned before=points, issued=emits;
        if (gfx2_present(a,0,3,0,1,1) || gf_bar1[3] || points!=before || emits!=issued)
            pc98_host_exit(5);
        gfx_present_rect(3,0,1,1);
        if (gf_bar1[3]!=0x78) pc98_host_exit(5);
        fail_page_alloc=page_allocs+1;
        if (gfx2_screen_surface(a,0,GFX2_ROLE_DRAW,&d)!=OS32_ERR_NOSPC || d || gf_bar1[3]!=0x78)
            pc98_host_exit(2);
    }
    if (ROUTE_CASE>=4 && gfx_backend_geforce.policy!=GFX_POLICY_DIRECT) pc98_host_exit(9);
    if (ROUTE_CASE==4) {
        direct(a,gen);
        unsigned freed=page_frees, reserved=reservations(), used=heap_used_blocks(adapter);
        route_call_active=1;
        if (gfx2_display_leave(a) || releases!=2 || page_frees!=freed+2) pc98_host_exit(7);
        if (heap_used_blocks(adapter)+2!=used || reservations()+2!=reserved ||
            adapter->fence.completed!=adapter->fence.issued) pc98_host_exit(14);
        pc98_host_exit(0);
    }
    if (ROUTE_CASE!=4) channel.staging_live=false;
    unsigned allocated=next_page, reserved=reservations();
    struct gfx2_heap heap_before=adapter->heap;
    if (ROUTE_CASE!=2 && gfx2_screen_surface(a,0,GFX2_ROLE_DRAW,&d)) pc98_host_exit(2);
    if (ROUTE_CASE==5 || !ROUTE_CASE) {
        GFX2_SurfaceDesc desc;
        if (gfx2_surface_desc(d,&desc) || desc.pool!=GFX2_POOL_SYSMEM ||
            next_page-allocated!=DIRTY_PAGES+(desc.pitch*desc.h+PAGE_SIZE-1)/PAGE_SIZE ||
            reservations()!=reserved || adapter->heap.n!=heap_before.n ||
            memcmp(heap_before.blk,adapter->heap.blk,heap_before.n*sizeof(heap_before.blk[0])))
            pc98_host_exit(9);
        if (ROUTE_CASE==5) pc98_host_exit(0);
    }
    if (!ROUTE_CASE) {
        u8 initial_draw=1;
        submit(a,gen,(GFX2_Op){.op=GFX2_OP_READBACK,.src=d,.sx=3,.sw=1,.sh=1,
            .pitch=1,.data=(u32)&initial_draw});
        unsigned syncs=points;
        if (initial_draw || gfx2_present_draw(a,0,0,0,W,H) || gf_bar1[3]!=0x78 || points!=syncs)
            pc98_host_exit(2);
        pixel(a,gen,d);
        legacy(a,gen,d,&fb);
        pc98_host_exit(0);
    }
    unsigned returned_pages=page_frees;
    unsigned freed=heap_frees, dead=releases, cells=cell_accesses, restored=restore_calls, cursor=cursor_calls;
    cell_step=0;
    route_call_active=1;
    rc=gfx2_display_leave(a);
    route_call_active=0;

    if (rc!=(ROUTE_CASE==1 ? OS32_ERR_IO : 0) ||
        (adapter->state==GFX2_AD_LOST_HELD)!=(ROUTE_CASE==1 || ROUTE_CASE==2) ||
        gfx2_active()->v1!=&gfx_backend_pc98 ||
        releases-dead!=(d && ROUTE_CASE!=1) || page_frees-returned_pages!=releases-dead+!!d ||
        (d && gfx2_surface_desc(d,&(GFX2_SurfaceDesc){0})!=OS32_ERR_STALE) ||
        (ROUTE_CASE==1 && heap_frees!=freed+2)) pc98_host_exit(7);
    if (stops!=1 || restore_calls!=restored+1 || cursor_calls!=cursor+1 || cell_accesses<=cells ||
        !(stop_step<port_step && port_step<restore_step && restore_step<cell_step && cell_end_step<cursor_step) ||
        !pc98_console_safe() || route_value!=PC98_ROUTE_98) pc98_host_exit(8);
    pc98_host_exit(0);
}
#endif
