/* M2MF receives real packets. Its three DMA objects have separate storage. */
#include "sys/dev/video/geforce/gf_v2_ops.c"
#include "sys/dev/video/geforce/display/api.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/vram_layout.h"

static u8 vram[8192], gart[8192], staging[4096], bar0[GF_VRAM_SIZE_REG+4];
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
void *memset(void *p, int value, unsigned bytes)
{
    for (unsigned i=0; i<bytes; ++i) ((u8 *)p)[i]=value;
    return p;
}
static int clock_us(void *opaque, u32 *now) { *now=100; return 0; }
/* The CPU may touch home only after the fence left by the fixture retired. */
static int point(void *opaque) { if (held && waits == held_waits) finish(4); return 0; }
int gf2_fault_check(struct gf2_chan *c) { return 0; }
int gf2_kick(struct gf2_chan *c) { return 0; }
int gf2_fence_emit(struct gf2_chan *c, struct gf2_fence *out, u32 dl)
{ *out=(struct gf2_fence){1, ++c->seq}; return 0; }
int gf2_fence_wait(struct gf2_chan *c, struct gf2_fence fence, u32 dl)
{ if (fence.seq != c->seq) finish(1); ++waits; return 0; }
static u8 *memory(u32 handle)
{
    if (handle == GF3_HANDLE_PCI_DMA) return staging;
    if (handle == GF3_HANDLE_GART_DMA) return gart;
    if (handle == GF3_HANDLE_VRAM_DMA) return vram;
    finish(1); return NULL;
}
int gf2_emit(struct gf2_chan *c, u8 sub, u16 method, bool ni, const u32 *v, u16 n, u32 dl)
{
    ++packets;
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
        for (u32 y=0; y<v[5]; ++y)
            for (u32 x=0; x<v[4]; ++x) {
                u32 src=v[0]+y*v[2]+x, dst=v[1]+y*v[3]+x;
                if (src >= (in_dma == GF3_HANDLE_PCI_DMA ? sizeof(staging) : sizeof(vram)) ||
                    dst >= (out_dma == GF3_HANDLE_PCI_DMA ? sizeof(staging) : sizeof(vram))) finish(1);
                memory(out_dma)[dst]=memory(in_dma)[src];
            }
    }
    return 0;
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
    struct gfx2_exec ex={.op=&op, .src=&g, .dst=&v, .clip={3,2,3,2}};
    u8 band[14]={0};
    u8 expected[6]={1,2,3,4,5,6};
    for (u32 i=0;i<6;++i) gart[g.gpu_off+18+(i/3)*16+i%3]=expected[i];
    if (gf_backend_v2.check(&gf_v2_inst,&ex) || packets ||
        gf_backend_v2.emit(&gf_v2_inst,&ex,1) || waits!=1) finish(2);
    op.op=GFX2_OP_READBACK; op.sx=3; op.sy=2; ex.src=&v;
    if (gf_backend_v2.readback(&gf_v2_inst,&ex,band) || waits!=2) finish(2);
    for (u32 i=0;i<14;++i)
        if (band[i] != (i%7<3 ? expected[3*(i/7)+i%7] : 0)) finish(2);
    for (u32 i=0;i<6;++i) band[(i/3)*7+i%3]+=10;
    op.op=GFX2_OP_HOSTDATA; ex.src=NULL; ex.cpu=band; ex.cpu_pitch=7;
    if (gf_backend_v2.emit(&gf_v2_inst,&ex,2) || waits!=3) finish(2);
    op.op=GFX2_OP_COPY; op.dx=2; op.dy=1; ex.clip=(struct gfx2_rect){2,1,3,2};
    ex.src=&v; ex.dst=&g;
    if (gf_backend_v2.emit(&gf_v2_inst,&ex,3) || waits!=4) finish(2);
    for (u32 i=0;i<sizeof(vram);++i) {
        u32 vr=i-4096-131, gr=i-4113-18;
        if (vram[i] != (vr/64<2 && vr%64<3 ? expected[(vr/64)*3+vr%64]+10 : 0) ||
            gart[i] != (gr/16<2 && gr%16<3 ? expected[(gr/16)*3+gr%16]+10 : 0)) finish(2);
    }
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
    u8 pixels[20]={1,2,3,4,5,6,7,8,0,0,11,12,13,14,15,16,17,18};
    struct gf3_ram ram={pixels,sizeof(pixels),10};
    for (int fmt=GF3_INDEX8;fmt<=GF3_XRGB8888;++fmt) {
        u32 cpp=1u<<fmt;
        for (u32 h=0;h<2;++h) {
            state.head[h].enabled=true;
            state.head[h].front=(struct gf3_surface){.off=h*4096, .bytes=512, .width=8, .height=3,
                .pitch=64*(h+1), .fmt=fmt, .reservation_id=nodes[h].value.reservation_id,
                .generation=nodes[h].value.generation};
        }
        for (u32 h=0;h<2;++h) for (int in_vram=0;in_vram<2;++in_vram) {
            memset(vram,0xa5,sizeof(vram));
            u8 draw_pixels[120]={0}, output[20]={0};
            struct gfx2_surf draw={.kva=draw_pixels, .bytes=sizeof(draw_pixels), .pitch=40,
                .w=8, .h=3, .fmt=GFX2_FMT_INDEX8+fmt, .pool=GFX2_POOL_SYSMEM};
            if (in_vram) draw=(struct gfx2_surf){.gpu_off=2048, .bytes=512, .pitch=192,
                .w=8, .h=3, .fmt=GFX2_FMT_INDEX8+fmt, .pool=GFX2_POOL_VRAM,
                .priv={nodes[2].value.reservation_id,nodes[2].value.generation}};
            struct gf3_rect first={3,1,2,2}, second={1,0,1,1};
            struct gf3_ram read={output,sizeof(output),10};
            u32 pitch=64*(h+1), before=waits;
            if (gf_draw_rows(&draw,true,first,&ram) || gf_draw_rows(&draw,true,second,&ram) ||
                gf_draw_rows(&draw,false,first,&read)) finish(4);
            if (in_vram ? waits==before : waits!=before) finish(4);
            for (u32 i=0;i<20;++i)
                if (output[i] != (i%10<2*cpp ? pixels[i] : 0)) finish(4);
            /* An outstanding v2 fence retires before the CPU writes home. */
            if (gf_backend_v2.fence_emit(&gf_v2_inst,1,7)) finish(4);
            before=held_waits=waits; held=1;
            if (gf_draw_present(h,&draw,first)) finish(4);
            held=0;
            if (!in_vram && !h && waits!=before+1) finish(4);
            if (waits==before) finish(4);
            for (u32 i=0;i<sizeof(vram);++i) {
                u32 at=i-h*4096-pitch-3*cpp, dv=i-2048-192-3*cpp, sv=i-2048-cpp;
                u8 want=0xa5;
                if (at/pitch<2 && at%pitch<2*cpp) want=pixels[10*(at/pitch)+at%pitch];
                if (in_vram && dv/192<2 && dv%192<2*cpp) want=pixels[10*(dv/192)+dv%192];
                if (in_vram && sv<cpp) want=pixels[sv];
                if (vram[i] != want) finish(4);
            }
            memset(output,0,sizeof(output));
            if (gf_draw_rows(&draw,false,second,&read) || gf_draw_present(h,&draw,second)) finish(4);
            for (u32 i=0;i<cpp;++i)
                if (output[i]!=pixels[i] || vram[h*4096+cpp+i]!=pixels[i]) finish(4);
            if (gf_draw_present(h,&draw,(struct gf3_rect){7,2,2,1})!=OS32_ERR_INVAL) finish(4);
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
    for (u32 h=0;h<2;++h)
        if (gf_vram_reserve(&ch,&nodes[h],4096*h,512,&nodes[h])) finish(1);
    if (gf_vram_reserve(&ch,&nodes[2],2048,512,&nodes[2])) finish(1);
    platform.display_phys=(uptr)vram; platform.bar0_phys=(uptr)bar0; platform.point=point;
    transfers();
    fronts();
    finish(0);
}
