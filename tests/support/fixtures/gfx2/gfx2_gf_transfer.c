/* M2MF receives real packets. Its three DMA objects have separate storage. */
#include "sys/dev/video/geforce/gf_v2_ops.c"
#include "sys/dev/video/geforce/display/api.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/vram_layout.h"

int gfx2_mirror_new(u32 w, u32 h, u32 fmt, struct gfx2_surf **out) { __builtin_trap(); }
void gfx2_mirror_drop(struct gfx2_surf *s) { if (s) __builtin_trap(); }
i32 gf4_flip_complete(struct gf4_ctx *c, u8 h, u32 dl) { __builtin_trap(); }
int gfx2_sysmem_alloc(struct gfx2_surf *s, u32 owner) { __builtin_trap(); }
int gfx2_sysmem_free(struct gfx2_surf *s) { __builtin_trap(); }
int gf_v2_apply_palette(void *provider, u32 first, u32 count, const u32 *rgb) { __builtin_trap(); }

static u8 vram[3*32768], gart[8192], staging[GF3_STAGING_BYTES], bar0[GF_VRAM_SIZE_REG+4];
enum { VRAM_GUARD=0xa5, GART_GUARD=0x5a, BAND_GUARD=0x3c };
static struct gf_foundation f;
static struct gf2_chan ch;
static struct gf3_ctx accel;
static struct gf4_state state;
static struct gf4_ctx display = {.state=&state, .ch=&ch, .accel=&accel};
static const struct gf4_test_ops ops = {.ctx=&display};
static const struct gf4_test_ops *slot = &ops;
static struct geforce_platform platform;
static const GeforceModuleContext module = {.display_out=&slot, .platform=&platform};
const GeforceModuleContext *geforce_context = &module;
static struct gf_vram_reservation_node nodes[3];
static u32 packets, waits, in_dma, out_dma, held, held_waits;
static void finish(int rc)
{
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
    __builtin_unreachable();
}
void *memset(void *p, int value, unsigned bytes);
static u8 work[16384];
static u32 allocated, blits, ifcs, downloads, uploads, points;
/* Each transfer here fits one M2MF packet per fence. */
static struct {
    u32 in, out, src, dst, sp, dp, bytes, rows;
    struct gf2_fence fence;
} dma;
static u32 band_end, total_rows;
void *kmalloc(u32 size)
{
    if (!size || allocated || size>sizeof(work)) finish(5);
    allocated=size;
    return work;
}
void kfree(void *ptr)
{
    if (ptr!=work || !allocated) finish(5);
    allocated=0;
}
static int clock_us(void *opaque, u32 *now) { *now=100; return 0; }
/* The CPU may touch home only after the fence left by the fixture retired. */
static int point(void *opaque)
{
    if (held && waits == held_waits) finish(4);
    if (MISFIT && (dma.rows || downloads!=band_end || points>=band_end)) finish(5);
    ++points;
    return 0;
}
int gf2_fault_check(struct gf2_chan *c) { return 0; }
int gf2_kick(struct gf2_chan *c) { return 0; }
int gf2_fence_emit(struct gf2_chan *c, struct gf2_fence *out, u32 dl)
{
    *out=(struct gf2_fence){c->epoch, ++c->seq};
    if (dma.rows && !dma.fence.seq) dma.fence=*out;
    return 0;
}
static u8 *memory(u32 handle, u32 at)
{
    if (handle == GF3_HANDLE_PCI_DMA && at < sizeof(staging)) return staging+at;
    if (handle == GF3_HANDLE_GART_DMA && at < sizeof(gart)) return gart+at;
    if (handle == GF3_HANDLE_VRAM_DMA && at < sizeof(vram)) return vram+at;
    finish(1); return NULL;
}
int gf2_fence_wait(struct gf2_chan *c, struct gf2_fence fence, u32 dl)
{
    if (fence.epoch!=c->epoch || fence.seq!=c->seq) finish(1);
    ++waits;
    if (!dma.rows) return 0;
    if (fence.epoch!=dma.fence.epoch || fence.seq!=dma.fence.seq) finish(1);
    for (u32 y=0; y<dma.rows; ++y)
        for (u32 x=0; x<dma.bytes; ++x)
            *memory(dma.out,dma.dst+y*dma.dp+x)=*memory(dma.in,dma.src+y*dma.sp+x);
    if (dma.in==GF3_HANDLE_PCI_DMA) uploads+=dma.rows;
    if (dma.out==GF3_HANDLE_PCI_DMA) downloads+=dma.rows;
    dma.rows=0;
    return 0;
}
int gf2_emit(struct gf2_chan *c, u8 sub, u16 method, bool ni, const u32 *v, u16 n, u32 dl)
{
    ++packets;
    if (sub == GF3_SUBC_BLIT && method == 0x300) ++blits;
    if (sub == GF3_SUBC_IFC) ++ifcs;
    static u32 base, pitch, cpp, offset, bytes, src_base, src_pitch;
    if (sub == GF3_SUBC_SURFACE2D && method == 0x300 && n == 4) {
        base=v[3]; pitch=v[1]>>16; src_base=v[2]; src_pitch=v[1]&0xffffu;
        cpp=v[0]==1 ? 1 : v[0]==4 ? 2 : 4;
    }
    if (sub == GF3_SUBC_BLIT && method == 0x300 && n == 3)
        for (u32 y=0; y<v[2]>>16; ++y)
            for (u32 x=0; x<(v[2]&0xffffu)*cpp; ++x) {
                u32 from=src_base+((v[0]>>16)+y)*src_pitch+(v[0]&0xffffu)*cpp+x;
                u32 to=base+((v[1]>>16)+y)*pitch+(v[1]&0xffffu)*cpp+x;
                if (from>=sizeof(vram) || to>=sizeof(vram)) finish(1);
                vram[to]=vram[from];
            }
    if (sub == GF3_SUBC_IFC && method == 0x304 && n == 3) {
        offset=base+(v[0]>>16)*pitch+(v[0]&0xffffu)*cpp;
        bytes=(v[1]&0xffffu)*cpp;
    }
    if (sub == GF3_SUBC_IFC && method == 0x400) {
        if (offset>sizeof(vram) || bytes>sizeof(vram)-offset || bytes>4u*n) finish(1);
        for (u32 i=0;i<bytes;++i) vram[offset+i]=(u8)(v[i/4]>>(8*(i%4)));
    }
    if (sub != GF3_SUBC_M2MF) return 0;
    if (method == 0x184 && n == 2) { in_dma=v[0]; out_dma=v[1]; }
    if (method == 0x30c && n == 8) {
        if (dma.rows) finish(MISFIT ? 5 : 1);
        if (MISFIT && out_dma==GF3_HANDLE_PCI_DMA) {
            /* Finish the previous band before reusing the CPU buffer. */
            if (downloads==band_end) {
                if (points+uploads!=band_end || !v[4]) finish(5);
                band_end+=allocated/v[4];
                if (band_end>total_rows) band_end=total_rows;
            }
            if (downloads+v[5]>band_end) finish(5);
        }
        if (MISFIT && in_dma==GF3_HANDLE_PCI_DMA &&
            (downloads!=band_end || uploads+v[5]>band_end)) finish(5);
        dma.in=in_dma; dma.out=out_dma;
        dma.src=v[0]; dma.dst=v[1]; dma.sp=v[2]; dma.dp=v[3];
        dma.bytes=v[4]; dma.rows=v[5]; dma.fence.seq=0;
    }
    return 0;
}

/* Each edge transfers the same three bytes on each of two rows. */
static void check_transfer(const u8 *dst, u32 bytes, u32 start, u32 pitch,
                           const u8 *pixels, u8 guard)
{
    for (u32 i=0;i<bytes;++i) {
        u32 at=i-start, row=at/pitch, col=at%pitch;
        if (dst[i] != (row<2 && col<3 ? pixels[3*row+col] : guard)) finish(2);
    }
}

static void transfers(void)
{
    struct gfx2_surf v={.pool=GFX2_POOL_VRAM, .fmt=GFX2_FMT_INDEX8, .w=8, .h=4,
        .pitch=64, .bytes=256, .gpu_off=4096,
        .priv={nodes[1].value.reservation_id,nodes[1].value.generation}};
    struct gfx2_surf g={.pool=GFX2_POOL_GART, .fmt=v.fmt, .w=8, .h=4,
        .pitch=16, .bytes=64, .gpu_off=4113};
    GFX2_Op op={.op=GFX2_OP_COPY, .rop=0xcc, .sx=2, .sy=1, .dx=3, .dy=2,
        .sw=3, .sh=2, .dw=3, .dh=2, .pitch=7};
    struct gfx2_exec ex={.planemask=0xff,.op=&op, .src=&g, .dst=&v, .clip={3,2,3,2}};
    u8 band[14];
    const u8 expected[6]={1,2,3,4,5,6}, updated[6]={11,12,13,14,15,16};
    u32 v_start=v.gpu_off+op.dy*v.pitch+op.dx;
    u32 g_start=g.gpu_off+op.sy*g.pitch+op.sx;
    memset(vram,VRAM_GUARD,sizeof(vram));
    memset(gart,GART_GUARD,sizeof(gart));
    memset(band,BAND_GUARD,sizeof(band));
    for (u32 i=0;i<6;++i) gart[g_start+(i/3)*g.pitch+i%3]=expected[i];
    if (gf_backend_v2.check(&gf_v2_inst,&ex) || packets ||
        gf_backend_v2.emit(&gf_v2_inst,&ex,1) || waits!=1) finish(2);
    check_transfer(vram,sizeof(vram),v_start,v.pitch,expected,VRAM_GUARD);
    check_transfer(gart,sizeof(gart),g_start,g.pitch,expected,GART_GUARD);
    op.op=GFX2_OP_READBACK; op.sx=3; op.sy=2; ex.src=&v;
    if (gf_backend_v2.readback(&gf_v2_inst,&ex,band) || waits!=2) finish(2);
    check_transfer(band,sizeof(band),0,op.pitch,expected,BAND_GUARD);
    check_transfer(vram,sizeof(vram),v_start,v.pitch,expected,VRAM_GUARD);
    for (u32 i=0;i<6;++i) band[(i/3)*op.pitch+i%3]=updated[i];
    op.op=GFX2_OP_HOSTDATA; ex.src=NULL; ex.cpu=band; ex.cpu_pitch=op.pitch;
    if (gf_backend_v2.emit(&gf_v2_inst,&ex,2) || waits!=3) finish(2);
    check_transfer(vram,sizeof(vram),v_start,v.pitch,updated,VRAM_GUARD);
    check_transfer(band,sizeof(band),0,op.pitch,updated,BAND_GUARD);
    op.op=GFX2_OP_COPY; op.dx=2; op.dy=1; ex.clip=(struct gfx2_rect){2,1,3,2};
    ex.src=&v; ex.dst=&g;
    if (gf_backend_v2.emit(&gf_v2_inst,&ex,3) || waits!=4) finish(2);
    check_transfer(gart,sizeof(gart),g_start,g.pitch,updated,GART_GUARD);
    check_transfer(vram,sizeof(vram),v_start,v.pitch,updated,VRAM_GUARD);
    u32 before=packets;
    for (int side=0;side<2;++side) {
        struct gfx2_surf *s=side ? &g : &v;
        u32 saved=s->bytes;
        s->bytes=16;
        if (gf_backend_v2.check(&gf_v2_inst,&ex)!=OS32_ERR_NOSYS ||
            gf_backend_v2.emit(&gf_v2_inst,&ex,4)!=OS32_ERR_NOSYS || packets!=before) finish(3);
        s->bytes=saved;
    }
    v.priv[1]++;
    if (gf_backend_v2.check(&gf_v2_inst,&ex)!=OS32_ERR_IO ||
        gf_backend_v2.emit(&gf_v2_inst,&ex,5)!=OS32_ERR_IO || packets!=before) finish(3);
    v.priv[1]--;
}

static void fronts(void)
{
    u8 pixels[2][20]={
        {1,2,3,4,5,6,7,8,0,0,11,12,13,14,15,16,17,18},
        {21,22,23,24},
    };
    struct gf3_rect rects[2]={{3,1,2,2}, {1,0,1,1}};
    for (int fmt=GF3_INDEX8;fmt<=GF3_XRGB8888;++fmt) {
        u32 cpp=1u<<fmt;
        for (u32 h=0;h<2;++h) {
            state.head[h].enabled=true;
            state.head[h].front=(struct gf3_surface){.off=h*4096, .bytes=512, .width=8, .height=3,
                .pitch=64*(h+1), .fmt=fmt, .reservation_id=nodes[h].value.reservation_id,
                .generation=nodes[h].value.generation};
        }
        for (u32 h=0;h<2;++h) for (int in_vram=0;in_vram<2;++in_vram) {
            memset(vram,VRAM_GUARD,sizeof(vram));
            u8 draw_pixels[120]={0}, output[20];
            struct gfx2_surf draw={.kva=draw_pixels, .bytes=sizeof(draw_pixels), .pitch=40,
                .w=8, .h=3, .fmt=GFX2_FMT_INDEX8+fmt, .pool=GFX2_POOL_SYSMEM};
            if (in_vram) draw=(struct gfx2_surf){.gpu_off=2048, .bytes=512, .pitch=192,
                .w=8, .h=3, .fmt=GFX2_FMT_INDEX8+fmt, .pool=GFX2_POOL_VRAM,
                .priv={nodes[2].value.reservation_id,nodes[2].value.generation}};
            struct gf3_ram read={output,sizeof(output),10};
            u32 head_off=h*4096, pitch=64*(h+1);
            struct native_screen screen = {.backing=&draw};
            GFX2_ModeInfo mode = {.fmt=draw.fmt, .w=8, .h=3};
            if (gf_backend_v2.fence_emit(&gf_v2_inst,1,7)) finish(4);
            if (gf_draw_ops.bind_screen(NULL, h, &mode, &screen) ||
                gf_draw_ops.front_row(screen.ctx, 3, 2, 2, pixels[0]) ||
                gf_draw_ops.front_row(screen.ctx, 7, 2, 1, pixels[1])) finish(4);
            for (u32 i=0; i<sizeof(vram); ++i) {
                u32 j=i-head_off-2*pitch;
                u8 want=j-3*cpp<2*cpp ? pixels[0][j-3*cpp] :
                        j-7*cpp<cpp ? pixels[1][j-7*cpp] : VRAM_GUARD;
                if (vram[i]!=want) finish(4);
            }
            gf_draw_release(screen.ctx);
            memset(vram,VRAM_GUARD,sizeof(vram));
            u32 before=waits;
            for (u32 n=0;n<2;++n) {
                struct gf3_ram ram={pixels[n],sizeof(pixels[n]),read.pitch};
                if (gf_draw_rows(&draw,true,rects[n],&ram)) finish(4);
            }
            for (u32 n=0;n<2;++n) {
                struct gf3_rect r=rects[n];
                memset(output,BAND_GUARD,sizeof(output));
                if (gf_draw_rows(&draw,false,r,&read)) finish(4);
                if (!n && (in_vram ? waits==before : waits!=before)) finish(4);
                for (u32 i=0;i<sizeof(output);++i)
                    if (output[i] != (i/read.pitch<r.h && i%read.pitch<r.w*cpp ? pixels[n][i] : BAND_GUARD))
                        finish(4);
                /* An outstanding v2 fence retires before the CPU writes home. */
                if (!n) {
                    if (gf_backend_v2.fence_emit(&gf_v2_inst,1,7)) finish(4);
                    before=held_waits=waits; held=1;
                }
                if (gf_draw_present(h,&draw,r)) finish(4);
                held=0;
                if (!n && ((!in_vram && !h && waits!=before+1) || waits==before)) finish(4);
                /* The HAL reads back the same band into a tightly pitched base. */
                u8 base[3*8*4];
                memset(base,BAND_GUARD,sizeof(base));
                struct gf3_ram confirmed={base+(r.y*8+r.x)*cpp,
                    sizeof(base)-(r.y*8+r.x)*cpp,8*cpp};
                if (gf_draw_rows(&draw,false,r,&confirmed)) finish(4);
                for (u32 i=0; i<sizeof(base); ++i) {
                    u32 j=i-(r.y*8+r.x)*cpp;
                    u8 want=j/(8*cpp)<r.h && j%(8*cpp)<r.w*cpp ?
                        pixels[n][j/(8*cpp)*read.pitch+j%(8*cpp)] : BAND_GUARD;
                    if (base[i]!=want) finish(4);
                }
                for (u32 i=0;i<sizeof(vram);++i) {
                    u32 first_front=i-head_off-pitch-3*cpp, second_front=i-head_off-cpp;
                    u32 first_draw=i-2048-192-3*cpp, second_draw=i-2048-cpp;
                    u8 want=VRAM_GUARD;
                    if (first_front/pitch<2 && first_front%pitch<2*cpp)
                        want=pixels[0][read.pitch*(first_front/pitch)+first_front%pitch];
                    if (n && second_front<cpp) want=pixels[1][second_front];
                    if (in_vram && first_draw/192<2 && first_draw%192<2*cpp)
                        want=pixels[0][read.pitch*(first_draw/192)+first_draw%192];
                    if (in_vram && second_draw<cpp) want=pixels[1][second_draw];
                    if (vram[i] != want) finish(4);
                }
            }
            if (gf_draw_present(h,&draw,(struct gf3_rect){7,2,2,1})!=OS32_ERR_INVAL) finish(4);
        }
    }
}
/* D3 §5 D-d. Both fronts span two bands. The short V case fits IFC's size limit
 * but fails its pitch check unless the upload explicitly selects M2MF. */
static void misfit_fronts(void)
{
    enum { SIZE=32768, ROW=1280, PITCH=ROW+4 };
    for (u32 i=0;i<3;++i)
        if (gf_vram_reserve(&ch,&nodes[i],SIZE*i,SIZE,&nodes[i])) finish(1);
    struct gfx2_surf draw={.gpu_off=2*SIZE,.bytes=SIZE,.pitch=ROW,.w=640,.h=20,
        .fmt=GFX2_FMT_RGB565,.pool=GFX2_POOL_VRAM,
        .priv={nodes[2].value.reservation_id,nodes[2].value.generation}};
    u8 *source=vram+draw.gpu_off;
    for (u32 i=0;i<20*ROW;++i) source[i]=(u8)(i+17*(i/ROW));
    for (u32 test=0;test<3;++test) {
        u32 h=test!=0;
        memset(vram,VRAM_GUARD,2*SIZE);
        struct gf3_surface *front=&state.head[h].front;
        *front=(struct gf3_surface){SIZE*h,SIZE,PITCH,640,20,GF3_RGB565,
            nodes[h].value.reservation_id,nodes[h].value.generation};
        struct gf3_rect r={0,1,640,test==1 ? 8 : 17};
        total_rows=r.h;
        band_end=blits=ifcs=downloads=uploads=points=0;
        u32 before=packets;
        front->bytes=ROW*20;
        if (gf_draw_present(h,&draw,r)!=OS32_ERR_NOSYS || packets!=before) finish(5);
        front->bytes=SIZE;
        if (gf_draw_present(h,&draw,r) || allocated || blits || ifcs || dma.rows ||
            downloads!=r.h || (h ? uploads!=r.h || points : uploads || points!=r.h)) finish(5);
        for (u32 i=0;i<2*SIZE;++i) {
            u32 at=i-front->off, y=at/PITCH, x=at%PITCH;
            u8 want=y>=r.y && y<r.y+r.h && x<ROW ? source[y*ROW+x] : VRAM_GUARD;
            if (vram[i]!=want) finish(5);
        }
    }
}

void _start(void)
{
    f.imem.vram_bytes=sizeof(vram); f.io.timing.clock_us=clock_us;
    ch=(struct gf2_chan){.f=&f, .B=sizeof(vram), .epoch=1, .state=GF2_RUN, .staging_live=true};
    ch.staging.va=staging; ch.staging.size=sizeof(staging);
    accel=(struct gf3_ctx){.ch=&ch, .epoch=1, .ready=true};
    gf_v2_inst.g3=&accel; gf_v2_inst.ch=&ch; gf_v2_inst.epoch=1;
    gf_v2_inst.gart.epoch=1; gf_v2_inst.gart.count=1;
    gf_v2_inst.gart.bind[0]=(struct gf_v2_gart_bind){.first=1,.n=1};
    gf3_range_query_set(&accel,gf_v2_gart_range,&gf_v2_inst);
    if (gf_vram_registry_init(&ch)) finish(1);
    platform.display_va=(volatile u8 *)vram; platform.bar0_va=(volatile u8 *)bar0;
    platform.display_phys=(uptr)vram; platform.bar0_phys=(uptr)bar0; platform.point=point;
    if (MISFIT) {
        state.head[0].enabled=state.head[1].enabled=true;
        misfit_fronts();
        finish(0);
    }
    for (u32 h=0;h<2;++h)
        if (gf_vram_reserve(&ch,&nodes[h],4096*h,512,&nodes[h])) finish(1);
    if (gf_vram_reserve(&ch,&nodes[2],2048,512,&nodes[2])) finish(1);
    transfers();
    fronts();
    finish(0);
}
