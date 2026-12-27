/* Use the display fixture's ordinary HAL adapter and reservation allocator. */
#include "gfx2_gf_display.c"
#include "expected_red.h"

static u32 src_off, dst_off, src_pitch, dst_pitch, cpp;
static u32 object, select, mono, color_pattern, rop3, solid, operation[8];
static u32 scale_dst, scale_size, scale_du, scale_dv, dma_in, dma_out, ifc_at, ifc_bytes;
static unsigned mono_selects, custom_sets;
static unsigned checks, dma_packets, ifc_packets;
static int hold_fence;
static u8 host[64*256];

static u32 pixel(u32 off)
{
    check(off <= sizeof(scan)-cpp, "pixel read extent");
    return gfx2_px_read(scan+off, cpp==1 ? GFX2_FMT_INDEX8 : GFX2_FMT_RGB565);
}

static void draw_pixel(u32 off, u32 src, u8 sub)
{
    u32 value=src;
    if (operation[sub]==1) {
        u32 pattern=select==1 ? mono : color_pattern;
        u32 old=pixel(off);
        value=0;
        for (u32 bit=0;bit<cpp*8;++bit) {
            u32 index=((pattern>>bit&1)<<2) | ((src>>bit&1)<<1) | (old>>bit&1);
            value |= (rop3>>index&1)<<bit;
        }
    }
    check(off <= sizeof(scan)-cpp, "pixel write extent");
    gfx2_px_write(scan+off,cpp==1 ? GFX2_FMT_INDEX8 : GFX2_FMT_RGB565,value);
}

int __wrap_gf2_kick(struct gf2_chan *c) { return 0; }
int __wrap_gf2_fence_poll(struct gf2_chan *c, struct gf2_fence f, int *done)
{ *done=!hold_fence; return 0; }

int __wrap_gf2_emit(struct gf2_chan *c,u8 sub,u16 m,bool ni,const u32 *v,u16 n,u32 dl)
{
    ++emits;
    if (sub==GF3_SUBC_SURFACE2D && m==0x300 && n==4) {
        cpp=v[0]==1 ? 1 : 2;
        src_pitch=v[1]&65535; src_off=v[2];
        decode_destination(v,&dst_off,&dst_pitch);
    } else if (sub==GF3_SUBC_MISC) {
        if (!m) object=v[0];
        else if (object==accel.obj[GF3_OBJ_PATTERN].handle) {
            if (m==0x30c) { select=v[0]; mono_selects+=select==1; custom_sets+=select==2; }
            if (m==0x310) mono=v[1];
            if (m==0x400 || m==0x500) color_pattern=v[0];
        } else if (object==accel.obj[GF3_OBJ_ROP].handle && m==0x300) rop3=v[0];
        else if (object==accel.obj[GF3_OBJ_SIFM].handle) {
            if (m==0x308) { scale_dst=v[2]; scale_size=v[3]; scale_du=v[4]; scale_dv=v[5]; }
            if (m==0x400)
                for (u32 y=0;y<scale_size>>16;++y)
                    for (u32 x=0;x<(scale_size&65535);++x) {
                        /* CENTER rounds to nearest, CORNER counts from the pixel edge. */
                        u32 bias=(v[1]&0x10000) && !(v[1]&0x1000000) ? 1u<<19 : 0;
                        u32 sx=(((u64)(v[3]&65535)<<16)+(u64)x*scale_du+bias)>>20;
                        u32 sy=(((u64)(v[3]>>16)<<16)+(u64)y*scale_dv+bias)>>20;
                        if (sx>=(v[0]&65535)) sx=(v[0]&65535)-1;
                        if (sy>=v[0]>>16) sy=(v[0]>>16)-1;
                        u32 from=v[2]+sy*(v[1]&65535)+sx*cpp;
                        u32 to=dst_off+((scale_dst>>16)+y)*dst_pitch+((scale_dst&65535)+x)*cpp;
                        check(to<=sizeof(scan)-cpp,"scale extent");
                        gfx2_px_write(scan+to,GFX2_FMT_RGB565,pixel(from));
                    }
        }
    } else if (sub==GF3_SUBC_GDI || sub==GF3_SUBC_BLIT) {
        if (m==0x2fc) operation[sub]=v[0];
        if (sub==GF3_SUBC_GDI && m==0x3fc) solid=v[0];
        if (sub==GF3_SUBC_GDI && m==0x400) {
            struct gf3_rect r=decode_rectangle(v);
            for (u32 y=0;y<r.h;++y)
                for (u32 x=0;x<r.w;++x)
                    draw_pixel(dst_off+(r.y+y)*dst_pitch+(r.x+x)*cpp,solid,sub);
        }
        if (sub==GF3_SUBC_BLIT && m==0x300)
            for (u32 y=0;y<v[2]>>16;++y)
                for (u32 x=0;x<(v[2]&65535);++x)
                    draw_pixel(dst_off+((v[1]>>16)+y)*dst_pitch+((v[1]&65535)+x)*cpp,
                               pixel(src_off+((v[0]>>16)+y)*src_pitch+((v[0]&65535)+x)*cpp),sub);
    } else if (sub==GF3_SUBC_M2MF) {
        if (m==0x184) { dma_in=v[0]; dma_out=v[1]; }
        if (m==0x30c) {
            ++dma_packets;
            bool upload=dma_in==GF3_HANDLE_PCI_DMA;
            check((upload ? dma_out : dma_in)==GF3_HANDLE_VRAM_DMA,"DMA direction");
            for (u32 y=0;y<v[5];++y) {
                u32 a=v[0]+y*v[2], b=v[1]+y*v[3];
                check(a+v[4]<=(upload ? sizeof(staging) : sizeof(scan)) &&
                      b+v[4]<=(upload ? sizeof(scan) : sizeof(staging)), "DMA extent");
                kmemcpy((upload ? scan : staging)+b,(upload ? staging : scan)+a,v[4]);
            }
        }
    } else if (sub==GF3_SUBC_IFC) {
        if (m==0x304) {
            ifc_at=dst_off+(v[0]>>16)*dst_pitch+(v[0]&65535)*cpp;
            ifc_bytes=(v[1]&65535)*cpp;
        }
        if (m==0x400) {
            ++ifc_packets;
            check(ifc_at+ifc_bytes<=sizeof(scan) && ifc_bytes<=4u*n,"IFC extent");
            kmemcpy(scan+ifc_at,v,ifc_bytes);
        }
    }
    return 0;
}

static int counted_check(void *ctx,const struct gfx2_exec *ex)
{ ++checks; return gf_backend_v2.check(ctx,ex); }

static struct gfx2_surf *make_surface(u32 fmt, u32 w, u32 h)
{
    u32 sid;
    int rc;
    check(!gfx2_surface_create(0,w,h,fmt,GFX2_POOL_VRAM,GFX2_USE_RENDER2D,&sid),"allocate V");
    struct gfx2_caller caller;
    check(!gfx2_caller_get(&caller),"surface owner");
    struct gfx2_surf *s=gfx2_surf_get(sid,caller.owner,&rc);
    check(s && !s->kva,"invisible surface");
    return s;
}

#define STR1(n) #n
#define STR(n) STR1(n)
#define query(op,rc,how) check_query(op, rc, how, "gfx2_check_actual line " STR(__LINE__))

static void check_query(const GFX2_Op *op,int expected,u32 route,const char *label)
{
    unsigned packets=emits, waits=fence_waits;
    u8 old[sizeof(staging)];
    u32 how=99;
    kmemcpy(old,staging,sizeof(old));
    check(gfx2_check_actual(0,gfx2_active()->gen,op,&how)==expected &&
          (expected || how==route),label);
    check(emits==packets && waits==fence_waits && !memcmp(old,staging,sizeof(old)),"gfx2_check_actual purity");
}

static void transfer_cases(void)
{
    struct gfx2_surf *s=make_surface(GFX2_FMT_RGB565,32,256);
    GFX2_Op op={.op=GFX2_OP_HOSTDATA,.dst=s->sid,.dw=32,.dh=255,.pitch=64,.data=(uptr)host};
    channel.staging_live=false;
    query(&op,0,GFX2_HOW_HW);
    submit(op);
    check(ifc_packets==255 && !dma_packets,"255 IFC rows");
    op.dh=256;
    query(&op,OS32_ERR_NOSPC,0);
    channel.staging_live=true;
    query(&op,0,GFX2_HOW_HW);
    submit(op);
    check(dma_packets && ifc_packets==255,"256 PCI rows");
    channel.staging_live=false;
    op.dw=op.dh=1;
    query(&op,OS32_ERR_NOSPC,0);
    op.dw=32;
    s->pitch-=2; s->w=31; op.dw=31;
    query(&op,0,GFX2_HOW_NOSUPPORT);
    struct gfx2_exec ex={.op=&op,.dst=s,.clip={0,0,31,1},.planemask=65535,.cpu=host,.cpu_pitch=64};
    unsigned packets=emits;
    check(gf_backend_v2.emit(&gf_v2_inst,&ex,1)==OS32_ERR_NOSYS && emits==packets,"invalid IFC pitch");
    s->w=32; s->pitch+=2;
    GFX2_Op get={.op=GFX2_OP_READBACK,.src=s->sid,.sw=32,.sh=1,.pitch=64,.data=(uptr)host};
    query(&get,OS32_ERR_NOSPC,0);
    s=make_surface(GFX2_FMT_INDEX8,32,256);
    op.dst=s->sid; op.dw=32; op.dh=255;
    query(&op,OS32_ERR_NOSPC,0);
    channel.staging_live=true;
    query(&op,0,GFX2_HOW_HW);
    unsigned pci=dma_packets;
    submit(op);
    check(dma_packets>pci && ifc_packets==255,"INDEX8 PCI");
}

static void route_cases(struct gfx2_surf *s,struct gfx2_surf *d)
{
    u32 how,done,fence;
    GFX2_Op op={.op=GFX2_OP_STRETCH,.rop=0xcc,.src=s->sid,.dst=d->sid,.sw=2,.sh=1,.dw=3,.dh=1};
    check(!gfx2_check_op(0,&op,s->fmt,GFX2_FMT_INDEX8,s->pool,d->pool,&how) && !how,"unsupported V shape");
    check(!gfx2_check_op(0,&op,s->fmt,d->fmt,GFX2_POOL_SYSMEM,GFX2_POOL_SYSMEM,&how) &&
          how==GFX2_HOW_SW,"S shape");
    query(&op,0,GFX2_HOW_HW);
    submit(op);
    op.flags=GFX2_F_CLIP; op.cx=16; op.cw=op.ch=1;
    for (int i=0;i<3;++i) {
        if (i==1) { op.op=GFX2_OP_COPY; op.dw=op.sw; }
        if (i==2) { op.op=GFX2_OP_FILL; op.src=op.sw=op.sh=0; op.rop=0xf0; }
        u32 calls=checks, packets=emits, issued=gfx2_active()->fence.issued;
        struct gfx2_rect dirty=d->dirty;
        query(&op,0,GFX2_HOW_SW);
        submit(op);
        check(!memcmp(&dirty,&d->dirty,sizeof(dirty)),"empty dirty");
        check(checks==calls && packets==emits && issued==gfx2_active()->fence.issued,"empty route");
    }

    struct gfx2_adapter *a=gfx2_active();
    op.flags=0; op.cx=op.cw=op.ch=0;
    query(&op,0,GFX2_HOW_HW);
    hold_fence=1;
    submit(op);
    u32 prior=d->last_write;
    check(prior && prior==a->fence.issued && !gfx2_fence_done(a,prior),"pending HW write");
    op.flags=GFX2_F_CLIP; op.cx=16; op.cw=op.ch=1;
    unsigned waits=fence_waits;
    fail_wait_from=waits+1;
    int rc=gfx2_submit(0,&op,1,a->gen,&done,&fence);
    check(fence_waits==waits,"empty fill waited for prior HW write");
    check(!rc && done==1 && fence==prior && d->last_write==prior,"empty fill with pending fence");
    fail_wait_from=hold_fence=0;
}

static void geom_cases(void)
{
    struct gf3_surface src=state.head[0].front;
    src.width=4097; src.height=1; src.pitch=src.bytes=8256; src.fmt=GF3_RGB565;
    struct gf3_surface dst=src;
    dst.off=8448; dst.width=dst.height=1; dst.pitch=dst.bytes=64;
    GFX2_Op op={.op=GFX2_OP_STRETCH,.rop=0xcc,.sx=4095,.sw=1,.sh=1,.dw=1,.dh=1};
    struct gfx2_exec ex={.op=&op,.clip={0,0,1,1}};
    check(!gf_v2_scale_geom(&gf_v2_inst,&ex,&src,&dst),"unaligned origin on wide surface");
    op.sx++;
    check(!gf_v2_scale_geom(&gf_v2_inst,&ex,&src,&dst),"rebased origin");
    op.sx=0; op.sw=2046;
    check(!gf_v2_scale_geom(&gf_v2_inst,&ex,&src,&dst),"maximum even SIFM width");
    op.sw++;
    check(gf_v2_scale_geom(&gf_v2_inst,&ex,&src,&dst)==OS32_ERR_NOSYS,"SIFM width overflows after rounding");
    op.sw=1; src.bytes=dst.off;
    check(!gf_v2_scale_geom(&gf_v2_inst,&ex,&src,&dst),"adjacent backing");
    src.bytes++;
    check(gf_v2_scale_geom(&gf_v2_inst,&ex,&src,&dst)==OS32_ERR_NOSYS,"one byte overlap");
}

static void get_pixels(struct gfx2_surf *s, void *buf,u32 w,u32 h,u32 pitch)
{
    submit((GFX2_Op){.op=GFX2_OP_READBACK,.src=s->sid,.sw=w,.sh=h,.data=(uptr)buf,.pitch=pitch});
}

static void scale_cases(struct gfx2_surf *s,struct gfx2_surf *d)
{
    GFX2_Op op={.op=GFX2_OP_STRETCH,.rop=0xcc,.src=s->sid,.dst=d->sid,
                .sx=3,.sy=2,.sw=3,.sh=2,.dx=1,.dy=1,.dw=3,.dh=2};
    for (int y=0;y<8;++y)
        for (int x=0;x<8;++x)
            gfx2_px_write(scan+s->gpu_off+y*s->pitch+x*2,s->fmt,0x100*y+x);
    kmemset(scan+d->gpu_off,0x93,d->bytes);
    struct gfx2_exec ex={.dst=d,.src=s,.op=&op,.clip={1,1,3,2},.planemask=65535};
    struct gf_draw_copy plan;
    check(gf_v2_plan(&gf_v2_inst,&ex,&plan)==0,"scale table");
    query(&op,0,GFX2_HOW_HW);
    submit(op);
    u16 got[4][5];
    get_pixels(d,got,5,4,10);
    for (int y=0;y<4;++y)
        for (int x=0;x<5;++x)
            check(got[y][x]==(y>=1 && y<=2 && x>=1 && x<=3 ?
                  0x100*(y+1)+x+2 : 0x9393),"scale origin and guards");
    struct gfx2_surf alias=*s;
    alias.flags |= GFX2_SF_ALIAS;
    ex.dst=&alias;
    unsigned packets=emits;
    check(gf_backend_v2.check(&gf_v2_inst,&ex)==OS32_ERR_NOSYS &&
          gf_backend_v2.emit(&gf_v2_inst,&ex,1)==OS32_ERR_NOSYS && emits==packets,"crossing alias");
    op.flags=GFX2_F_FILTER; query(&op,0,GFX2_HOW_HW);
    op.flags=GFX2_F_CLIP; op.cx=1; op.cy=1; op.cw=2; op.ch=2; query(&op,0,GFX2_HOW_HW);
    op.flags=op.cx=op.cy=op.cw=op.ch=0; op.dx=-1; query(&op,0,GFX2_HOW_SW);
    op.dx=1; op.dw=2; query(&op,0,GFX2_HOW_HW);
    op.dw=3; op.dst=op.src; op.dx=0; op.dy=0; query(&op,0,GFX2_HOW_SW);
}

static void patterned(struct gfx2_surf *d,u32 color)
{
    u32 colors[64];
    for (unsigned i=0;i<64;++i) colors[i]=color;
    GFX2_Op ops[2]={
        {.op=GFX2_OP_SET_PATTERN,.flags=GFX2_F_PAT_COLOR,.data=(uptr)colors},
        {.op=GFX2_OP_FILL,.flags=GFX2_F_PAT,.dst=d->sid,.dw=1,.dh=1,.rop=0xf0},
    };
    u32 done,f;
    check(!gfx2_submit(0,ops,2,gfx2_active()->gen,&done,&f) && done==2,"pattern batch");
    u32 got=0;
    get_pixels(d,&got,1,1,4);
    check(got==color,"next color pattern");
}

static unsigned draws;
static u8 last_alu;
static u32 last_mask;

int __real_gf3_fill_emit(struct gf3_ctx *,const struct gf3_surface *,struct gf3_rect,u32,u8,u32,u32);
int __wrap_gf3_fill_emit(struct gf3_ctx *c,const struct gf3_surface *d,struct gf3_rect r,
                         u32 color,u8 alu,u32 mask,u32 dl)
{
    ++draws; last_alu=alu; last_mask=mask;
    return __real_gf3_fill_emit(c,d,r,color,alu,mask,dl);
}
int __real_gf3_copy_emit(struct gf3_ctx *,const struct gf3_surface *,const struct gf3_surface *,
                         struct gf3_rect,u32,u32,u8,u32,u32);
int __wrap_gf3_copy_emit(struct gf3_ctx *c,const struct gf3_surface *s,const struct gf3_surface *d,
                         struct gf3_rect r,u32 x,u32 y,u8 alu,u32 mask,u32 dl)
{
    ++draws; last_alu=alu; last_mask=mask;
    return __real_gf3_copy_emit(c,s,d,r,x,y,alu,mask,dl);
}
static void probe_provider(struct gfx2_exec *ex,int want)
{
    unsigned before=emits;
    struct gf_draw_copy copy;
    check(gf_v2_plan(&gf_v2_inst,ex,&copy)==want &&
          gf_backend_v2.check(&gf_v2_inst,ex)==want && emits==before,"mask admission");
    check(gf_backend_v2.emit(&gf_v2_inst,ex,1)==want && (!want || emits==before),"mask issue");
}

static void masks(u32 fmt)
{
    struct gfx2_surf *s=make_surface(fmt,8,1), *d=make_surface(fmt,8,1);
    u32 full=fmt==GFX2_FMT_INDEX8 ? 255 : 65535;
    bool registered = REGISTERED || fmt == GFX2_FMT_RGB565;
    patterned(d,0x53);
    GFX2_Op op={.dst=d->sid,.dw=1,.dh=1};
    struct gfx2_exec ex={.op=&op,.dst=d,.clip={0,0,1,1}};
    for (int blit=0;blit<2;++blit) {
        op.op=blit ? GFX2_OP_COPY : GFX2_OP_FILL;
        ex.src=blit ? s : NULL;
        op.src=blit ? s->sid : 0; op.sw=op.sh=blit;
        for (int xor=0;xor<2;++xor) {
            op.rop=blit ? (xor ? 0x66 : 0xcc) : (xor ? 0x5a : 0xf0);
            for (unsigned input=0;input<8;++input) {
                u32 mask=(input&4 ? 0xaaaa : 0x5555)&full;
                u32 src=input&2 ? full : 0, dst=input&1 ? full : 0;
                gfx2_px_write(scan+s->gpu_off,fmt,src);
                gfx2_px_write(scan+d->gpu_off,fmt,dst);
                op.fg.v=src; ex.planemask=mask;
                unsigned before=draws, selects=mono_selects, colors=custom_sets;
                probe_provider(&ex,registered ? 0 : OS32_ERR_NOSYS);
                if (registered)
                    check(draws==before+1 && last_alu==(xor ? 6 : 3) && last_mask==mask &&
                          mono_selects==selects+1 && custom_sets==colors,"masked ALU and SELECT");
                u32 got=0;
                get_pixels(d,&got,1,1,4);
                u32 result=xor ? src^dst : src;
                check(got==(registered ? (result&mask)|(dst&~mask) : dst),"selected and preserved bits");
            }
        }
    }
    op.rop=0; probe_provider(&ex,OS32_ERR_NOSYS);
    op.rop=0xcc; op.flags=GFX2_F_SRCKEY; probe_provider(&ex,OS32_ERR_NOSYS);
    op.flags=GFX2_F_PAT; probe_provider(&ex,OS32_ERR_NOSYS);
    op.flags=0; op.op=GFX2_OP_LINE; op.rop=0xf0; op.dx=1; ex.clip.w=2;
    check(gf_backend_v2.check(&gf_v2_inst,&ex)==(registered ? 0 : OS32_ERR_NOSYS),"masked LINE");
    op.dx=0; op.rop=0xcc; ex.clip.w=1;
    op.op=GFX2_OP_COPY; op.fg.v=0;
    query(&op,0,GFX2_HOW_HW); submit(op);
    u32 got=0;
    get_pixels(d,&got,1,1,4); check(got==full,"full COPY after mask");
    patterned(d,0xac);
    struct gfx2_surf *wide=make_surface(GFX2_FMT_XRGB8888,8,1);
    ex.dst=wide; ex.src=NULL; op.op=GFX2_OP_FILL; op.rop=0xf0;
    probe_provider(&ex,REGISTERED ? OS32_ERR_NOSYS : 0);
}

static void visible_cases(struct gfx2_surf *s,struct gfx2_surf *d)
{
    s->kva=scan+s->gpu_off; d->kva=scan+d->gpu_off;
    u8 bits=0xa0;
    GFX2_Op mono={.op=GFX2_OP_MONO,.dst=d->sid,.dx=-1,.dw=4,.dh=1,
                  .fg={.v=3},.bg={.v=7},.pitch=1,.data=(uptr)&bits};
    u32 before=emits;
    for (int inner=0;inner<2;++inner) {
        kmemset(d->kva,0x93,d->pitch);
        if (inner) { mono.dx=0; mono.flags=GFX2_F_CLIP; mono.cx=1; mono.cw=2; mono.ch=1; }
        query(&mono,0,GFX2_HOW_SW); submit(mono);
        for (int x=0;x<8;++x) {
            int drawn=inner ? x>=1 && x<=2 : x<3;
            int value=bits & (0x80>>(x-mono.dx)) ? 3 : 7;
            check(gfx2_px_read(d->kva+2*x,d->fmt)==(drawn ? value : 0x9393),"mono origin");
        }
    }
    GFX2_Op op={.op=GFX2_OP_STRETCH,.rop=0xcc,.src=s->sid,.dst=d->sid,.sw=2,.sh=1,.dw=3,.dh=1};
    gfx2_px_write(s->kva,s->fmt,0x31); gfx2_px_write(s->kva+2,s->fmt,0x57);
    check(before==emits,"visible mono SW");
    query(&op,0,GFX2_HOW_HW); submit(op);
    before=emits;
    check(gfx2_px_read(d->kva,d->fmt)==0x31 && gfx2_px_read(d->kva+4,d->fmt)==0x57,"visible scale");
    /* Two descriptions of one reservation with different pitches. Moving
     * left on the first row keeps the reference independent of row ordering. */
    struct gfx2_surf original=*d;
    d->priv[0]=s->priv[0]; d->priv[1]=s->priv[1];
    d->kva=s->kva; d->gpu_off=s->gpu_off; d->pitch=2*s->pitch; d->h=2;
    d->bytes=d->pitch*d->h;
    op.op=GFX2_OP_COPY; op.sx=1; op.sw=op.dw=2;
    gfx2_px_write(s->kva+4,s->fmt,0x79);
    gfx2_px_write(s->kva+6,s->fmt,0x93);
    query(&op,0,GFX2_HOW_SW); submit(op);
    check(gfx2_px_read(d->kva,d->fmt)==0x57 && gfx2_px_read(d->kva+2,d->fmt)==0x79 &&
          gfx2_px_read(d->kva+6,d->fmt)==0x93,"overlap SW pixels");
    *d=original;
    check(before==emits && gfx2_active()->state==GFX2_AD_OK,"visible SW health");
    s->kva=d->kva=NULL;
}

/* D-b/C shares this row with C-1's software span writer. */
static void pattern_stretch(struct gfx2_surf *s,struct gfx2_surf *d)
{
    u8 bits[8]={0xa0};
    u32 colors[64]={0};
    s->kva=scan+s->gpu_off; d->kva=scan+d->gpu_off;
    for (int x=0;x<8;++x) gfx2_px_write(s->kva+2*x,s->fmt,0x5a);
    for (int kind=0;kind<3;++kind) {
        kmemset(d->kva,0x93,d->bytes);
        GFX2_Op batch[2]={
            {.op=GFX2_OP_SET_PATTERN,.data=(uptr)bits},
            {.op=GFX2_OP_STRETCH,.flags=GFX2_F_PAT,.rop=0xcc,.dst=d->sid,
             .src=s->sid,.dw=8,.dh=1,.sw=8,.sh=1}
        };
        if (!kind) batch[0].bg.x=GFX2_CX_TRANSPARENT;
        if (kind==2) { batch[0].flags=GFX2_F_PAT_COLOR; batch[0].data=(uptr)colors; }
        u32 done,f,packets=emits;
        check(!gfx2_submit(0,batch,2,gfx2_active()->gen,&done,&f) && done==2 &&
              emits==packets,"pattern and STRETCH in one SW batch");
        u32 changed=0;
        for (int x=0;x<8;++x) {
            u32 value=gfx2_px_read(d->kva+2*x,d->fmt);
            check(value==0x5a || value==0x9393,"pattern STRETCH pixel");
            if (value==0x5a) changed |= 1u<<x;
        }
        if (!kind && changed==255) {
            EXPECTED_RED("D-b/C: transparent STRETCH writes all eight pixels until C-1");
        } else check(changed==(kind ? 255u : 5u),"pattern STRETCH spans");
    }
    s->kva=d->kva=NULL;
}

void preflight_start(void)
{
    setup_gf_display();
    v2.check=counted_check;
    for (unsigned i=0;i<sizeof(accel.obj)/sizeof(accel.obj[0]);++i) accel.obj[i].handle=0x100+i;
    transfer_cases();
    struct gfx2_surf *s=make_surface(GFX2_FMT_RGB565,8,8);
    struct gfx2_surf *d=make_surface(GFX2_FMT_RGB565,8,8);
    route_cases(s,d);
    geom_cases();
    scale_cases(s,d);
    visible_cases(s,d);
    pattern_stretch(s,d);
    masks(GFX2_FMT_INDEX8);
    masks(GFX2_FMT_RGB565);
    passed();
}
