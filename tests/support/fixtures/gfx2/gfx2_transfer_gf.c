/* The D-b packet model runs the actual GF admission, IFC and PCI transfers. */
#include "gfx2_gf_preflight.c"
#include "extended.h"
#include "os32_gfx2_ext2d.h"

static struct transfer {
    u32 sid, op, pitch;
    struct gfx2_rect rect;
} offered[24], issued[24];
static unsigned offers, issues;
static u8 tiles[3][16384];
static unsigned sizes[3], used;
static bool tracing;
void *__real_kmalloc(u32);
void __real_kfree(void *);
void *__wrap_kmalloc(u32 n)
{
    if (!tracing) return __real_kmalloc(n);
    check(used<3 && n && n<16384,"tile size");
    tiles[used][n]=0x5a;
    sizes[used]=n;
    return tiles[used++];
}
void __wrap_kfree(void *p)
{
    if (!tracing) { __real_kfree(p); return; }
    check(used && p==tiles[used-1],"tile order");
    --used;
    check(tiles[used][sizes[used]]==0x5a,"tile guard");
}
int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    __builtin_trap();
}

int copy_caller_bytes(const struct caller_access *c, const void *p, void *out, u32 n)
{ kmemcpy(out,p,n); return 1; }

static void record(const struct gfx2_exec *e, bool issue)
{
    const GFX2_Op *o=e->op;
    bool up=o->op==GFX2_OP_HOSTDATA;
    const struct gfx2_surf *s=up ? e->dst : e->src;
    const struct gfx2_rect *r=&e->clip;
    if (!up && o->op!=GFX2_OP_READBACK) return;
    u32 bytes=s->fmt==GFX2_FMT_INDEX8 ? 1 : s->fmt==GFX2_FMT_RGB565 ? 2 : 4;
    check(!o->flags && !o->data && o->rop==GFX2_ROP_SRCCOPY && !e->pat && !e->runs &&
          !!e->cpu==issue && o->pitch==e->cpu_pitch && o->pitch==bytes*r->w &&
          e->planemask==(~0u>>(32-8*bytes)) && o->pitch*r->h<=16383 &&
          (up ? !e->src && o->dst==s->sid && o->dx==r->x && o->dy==r->y &&
                o->dw==r->w && o->dh==r->h :
                !e->dst && o->src==s->sid && o->sx==r->x && o->sy==r->y &&
                o->sw==r->w && o->sh==r->h),"private transfer");
    check(offers<24 && issues<24 && (issue || !issues),"preflight before issue");
    struct transfer t={s->sid,o->op,o->pitch,*r};
    if (issue) issued[issues++]=t;
    else offered[offers++]=t;
}
static int observe_check(void *ctx,const struct gfx2_exec *e)
{ record(e,false); return gf_backend_v2.check(ctx,e); }
static int observe_emit(void *ctx,const struct gfx2_exec *e,u32 f)
{ record(e,true); return gf_backend_v2.emit(ctx,e,f); }
static int observe_read(void *ctx,const struct gfx2_exec *e,u8 *buf)
{
    check(buf==e->cpu,"read into tile");
    record(e,true);
    return gf_backend_v2.readback(ctx,e,buf);
}
static void begin(void)
{
    offers=issues=dma_packets=ifc_packets=0;
    tracing=true;
}
static void end(unsigned count)
{
    tracing=false;
    check(!used && issues==count,"transfer count");
    if (!count) check(!dma_packets && !ifc_packets,"no packets before admission");
}
static void execute(const GFX2_ExtHeader *cmd,int expected,unsigned count)
{
    struct gfx2_ext_caller caller={.access={.owner=owner,.app_id=owner}};
    begin();
    u32 f=gfx2_active()->fence.issued;
    check(gfx2_extended_for(&caller,0,gfx2_active()->gen,cmd)==expected,"raw gfx2_extended result");
    if (expected) check(gfx2_active()->fence.issued==f && gfx2_active()->state==GFX2_AD_OK,
                        "rejection state");
    end(count);
}
static void matching(void)
{
    /* Each role here has a distinct sid. Repeated shapes need only one offer. */
    unsigned matched[24]={0};
    for (unsigned i=0;i<issues;++i) {
        const struct transfer *t=&issued[i];
        unsigned hits=0;
        for (unsigned j=0;j<offers;++j) {
            const struct transfer *q=&offered[j];
            if (q->sid!=t->sid || q->op!=t->op || q->rect.w!=t->rect.w ||
                q->rect.h!=t->rect.h || q->pitch!=t->pitch) continue;
            ++hits;
            if (q->rect.x==t->rect.x && q->rect.y==t->rect.y) matched[j]=1;
        }
        check(hits==1,"one offer per transfer shape");
    }
    for (unsigned j=0;j<offers;++j) check(matched[j],"offered rectangle issued");
}

static void solid_case(struct gfx2_surf *s)
{
    bool indexed=s->fmt==GFX2_FMT_INDEX8;
    unsigned bh=indexed ? 129 : 91, row=indexed ? 127 : 180;
    GFX2_Composite c={.h={2,sizeof(c)},.dst=s->sid,.src_kind=GFX2_SRC_SOLID,
        .solid=0xffff0000,.w=s->w,.hgt=s->h,.rule=GFX2_RULE_SRC};
    channel.staging_live=false;
    kmemset(scan+s->gpu_off,0xcd,s->bytes);
    if (indexed) {
        execute(&c.h,OS32_ERR_NOSPC,0);
        check(offers==1 && scan[s->gpu_off]==0xcd,"INDEX8 needs staging");
        channel.staging_live=true;
    }
    execute(&c.h,0,3);
    matching();
    for (unsigned i=0; i<3; ++i) {
        const struct transfer *t=&issued[i];
        check(t->op==GFX2_OP_HOSTDATA && t->sid==s->sid && t->pitch==row &&
              t->rect.x==0 && (u32)t->rect.y==i*bh && t->rect.w==s->w &&
              (u32)t->rect.h==(i==2 ? 1 : bh),"dense tile geometry");
    }
    check(indexed ? dma_packets && !ifc_packets : !dma_packets && ifc_packets==183,
          "PCI or IFC packets");
    for (unsigned y=0;y<s->h;++y) for (unsigned x=0;x<s->pitch;++x) {
        u8 want=x>=row ? 0xcd : indexed ? 10 : x%2 ? 0xf8 : 0;
        check(scan[s->gpu_off+y*s->pitch+x]==want,"dense output and padding");
    }
}

static void keyed(struct gfx2_surf *d)
{
    u8 data[180]={0};
    data[16]=0x34; data[17]=0x12;
    struct gfx2_surf *s;
    struct gfx2_alias_desc desc={.w=90,.h=1,.pitch=180,.bytes=180,.fmt=GFX2_FMT_RGB565,
        .role=GFX2_ROLE_CLIENT,.pool=GFX2_POOL_SYSMEM,.kva=data};
    check(!gfx2_surf_alias(gfx2_active(),&desc,&s),"S alias");
    GFX2_MaskedRop m={.h={1,sizeof(m)},.planemask=0xffff,.op={.op=GFX2_OP_COPY,
        .src=s->sid,.dst=d->sid,.sw=90,.dw=90,.sh=1,.dh=1,.rop=0xcc,.flags=GFX2_F_SRCKEY}};
    channel.staging_live=false;
    execute(&m.h,OS32_ERR_NOSPC,0);
    check(offers==2 && offered[0].op==GFX2_OP_HOSTDATA && offered[0].pitch==180 &&
          offered[1].op==GFX2_OP_HOSTDATA && offered[1].pitch==2,"shortest PUT");
    channel.staging_live=true;
    execute(&m.h,0,1);
    check(offers==2 && issued[0].op==GFX2_OP_HOSTDATA && issued[0].rect.x==8 &&
          issued[0].pitch==2 && dma_packets==1 && !ifc_packets &&
          scan[d->gpu_off+16]==0x34 && scan[d->gpu_off+17]==0x12 &&
          scan[d->gpu_off+15]==0xf8 && !scan[d->gpu_off+18],"one pixel PCI");
}

static void conversion(void)
{
    struct gfx2_surf *s=make_surface(GFX2_FMT_XRGB8888,4096,3);
    struct gfx2_surf *d=make_surface(GFX2_FMT_INDEX8,4096,3);
    GFX2_Composite c={.h={2,sizeof(c)},.src=s->sid,.dst=d->sid,.w=4096,.hgt=3,.rule=GFX2_RULE_SRC};
    for (unsigned i=0;i<3*4096;++i)
        gfx2_px_write(scan+s->gpu_off+4*i,s->fmt,(i&1) ? 0xff0000 : 0);
    execute(&c.h,0,12);
    matching();
    for (unsigned i=0;i<12;++i) {
        const struct transfer *t=&issued[i];
        check(t->sid==(i%2 ? d : s)->sid && t->op==(i%2 ? GFX2_OP_HOSTDATA : GFX2_OP_READBACK) &&
              t->rect.x==(int)(i/2%2)*2048 && t->rect.y==(int)i/4 && t->rect.w==2048 &&
              t->rect.h==1,"cross-format samples");
    }
    for (unsigned i=0;i<3*4096;++i)
        check(scan[d->gpu_off+i]==((i&1) ? 10 : 0),"converted pixels");

    c.sx=7; c.dx=12; c.w=1000;
    execute(&c.h,0,2);
    matching();
    const struct transfer *get=&issued[0];
    check(get->sid==s->sid && get->op==GFX2_OP_READBACK && get->pitch==4000 &&
          get->rect.x==7 && !get->rect.y && get->rect.w==1000 && get->rect.h==3,
          "multi-row GET");
    for (unsigned y=0;y<3;++y) for (unsigned x=0;x<1000;++x)
        check(scan[d->gpu_off+y*d->pitch+12+x]==((x&1) ? 0 : 10),"multi-row conversion");
}

static void read_rows(struct gfx2_surf *s)
{
    u8 out[39];
    GFX2_Op op={.op=GFX2_OP_READBACK,.src=s->sid,.sx=3,.sy=2,.sw=5,.sh=3,
        .data=(uptr)out,.pitch=13};
    for (unsigned y=0;y<3;++y) for (unsigned x=0;x<5;++x)
        scan[s->gpu_off+(2+y)*s->pitch+3+x]=10*y+x;
    for (int visible=0;visible<2;++visible) {
        if (visible) {
            s->kva=scan+s->gpu_off;
            channel.staging_live=false;
            begin();
            query(&op,OS32_ERR_NOSPC,0);
            end(0);
        }
        channel.staging_live=true;
        kmemset(out,0xb4,sizeof(out));
        begin();
        query(&op,0,GFX2_HOW_HW);
        end(0);
        check(offers==1 && offered[0].op==GFX2_OP_READBACK && offered[0].sid==s->sid &&
              offered[0].rect.w==5 && offered[0].rect.h==1,"query unique shape");
        begin();
        submit(op);
        end(3);
        matching();
        for (unsigned y=0;y<3;++y) {
            struct gfx2_rect r=issued[y].rect;
            check(r.x==3 && r.y==2+(int)y && r.w==5 && r.h==1,"readback geometry");
            for (unsigned x=0;x<13;++x)
                check(out[y*13+x]==(x<5 ? 10*y+x : 0xb4),"output pitch");
        }
    }
    s->kva=NULL;
}

void edges_start(void)
{
    setup_gf_display();
    v2.check=observe_check; v2.emit=observe_emit; v2.readback=observe_read;
    for (unsigned i=0;i<sizeof(accel.obj)/sizeof(accel.obj[0]);++i) accel.obj[i].handle=0x100+i;
    kmemset(gfx2_pal,0,256*sizeof(u32));
    gfx2_pal[10]=0xff0000;
    struct gfx2_surf *index=make_surface(GFX2_FMT_INDEX8,127,259);
    struct gfx2_surf *rgb=make_surface(GFX2_FMT_RGB565,90,183);
    solid_case(index);
    solid_case(rgb);
    keyed(rgb);
    conversion();
    read_rows(index);
    passed();
}
