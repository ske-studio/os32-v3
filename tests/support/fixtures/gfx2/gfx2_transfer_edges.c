/* D3 §5 F-1a and F-1b. Band geometry, preflight and execution. */
#define GFX2_EXT_DRAW_FIXTURE
#define GFX2_PIXEL_POOL_FIXTURE
#define GFX2_OVERLAP_FIXTURE
#include "gfx2_backing.c"
#include "extended.h"
#include "os32_gfx2_ext2d.h"

#ifdef __PPC__
int display_provider_present_ok(void) { return 1; }
void *memcpy(void *, const void *, u32) __attribute__((alias("kmemcpy")));
void *memset(void *, int, u32) __attribute__((alias("kmemset")));
#endif
void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }
int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    __builtin_trap();
}

int copy_caller_bytes(const struct caller_access *c, const void *p, void *dst, u32 bytes)
{
    if (c->owner != app.owner) return 0;
    kmemcpy(dst, p, bytes);
    return 1;
}

static u8 arena[5][16385];
static u32 sizes[5], live, denied, damaged;
void *kzalloc(u32 n) { __builtin_trap(); }
void *kmalloc(u32 n)
{
    if (live + 1 == denied || n > 16383 || live == 5) return NULL;
    sizes[live] = n;
    arena[live][n] = 0x5a;
    return arena[live++];
}
void kfree(void *p)
{
    if (!live || p != arena[live-1]) { damaged = 1; return; }
    --live;
    if (arena[live][sizes[live]] != 0x5a) damaged = 1;
}

static int sample(int i, int s, int d, int filter)
{
    int n = (2*i + 1)*s - filter*d;
    return n < 0 ? 0 : n/(2*d);
}

static int shapes(void)
{
    GFX2_Op op = {.op=GFX2_OP_STRETCH,.flags=GFX2_F_FILTER,.sw=4096,.dw=2459,
                  .sh=1,.dh=1,.sx=3,.sy=7,.dx=1,.dy=2};
    struct gfx2_ext_exec r = {.ex={.op=&op,.sv.fmt=GFX2_FMT_XRGB8888,.dv.fmt=GFX2_FMT_INDEX8}};
    for (int test=0; test<4; ++test) {
        if (test==1) { op.dw=4096; op.dh=op.sh=3; op.flags=0; }
        if (test==2) { op.dw=1024; op.sh=16; op.dh=4; op.flags=GFX2_F_FILTER; }
        if (test==3) { op.op=GFX2_OP_ALPHA; op.flags=0; }
        int filter = !!(op.flags & GFX2_F_FILTER);
        r.ex.clip = (struct gfx2_rect){op.dx,op.dy,op.dw,op.dh};
        struct gfx2_plan p = {.dense=test!=3,.get={EDGE_PCI},.put=EDGE_ROWS};
        gfx2_band_shape(&r,&p);
        if (!test && (p.tile_w!=1229 || p.tile_bytes[0]!=8192)) return 2;
        if (test==1 && (p.tile_w!=2048 || p.tile_h!=1)) return 2;
        unsigned count=0;
        for (int y=0; y<op.dh; y+=p.tile_h) for (int x=0; x<op.dw; x+=p.tile_w) {
            int w=op.dw-x, h=op.dh-y;
            if (w>p.tile_w) w=p.tile_w;
            if (h>p.tile_h) h=p.tile_h;
            struct gfx2_rect frag={x+op.dx,y+op.dy,w,h}, s, d;
            gfx2_band_rect(&r,&p,0,&frag,&s);
            gfx2_band_rect(&r,&p,2,&frag,&d);
            int l=sample(x,op.sw,op.dw,filter), t=sample(y,op.sh,op.dh,filter);
            int end=sample(x+w-1,op.sw,op.dw,filter)+filter+1;
            int bottom=sample(y+h-1,op.sh,op.dh,filter)+filter+1;
            if (end>op.sw) end=op.sw;
            if (bottom>op.sh) bottom=op.sh;
            if (s.x!=op.sx+l || s.y!=op.sy+t || s.w!=end-l || s.h!=bottom-t ||
                d.x!=frag.x || d.y!=frag.y || d.w!=w || d.h!=h ||
                4u*s.w*s.h>p.tile_bytes[0] || (u32)w*h>p.tile_bytes[2] ||
                p.tile_bytes[0]>16383 || p.tile_bytes[2]>16383) return 2;
            if (!test && (w!=(count==2 ? 1 : 1229) || s.w!=(int[]){2047,2048,2}[count])) return 2;
            ++count;
        }
        if (!test && count!=3) return 2;
    }
    GFX2_Composite c = {.h={2,sizeof(c)},.src_kind=GFX2_SRC_SOLID,.rule=GFX2_RULE_SRC};
    r.cmd=&c.h; r.ex.op=NULL; r.ex.clip=(struct gfx2_rect){0,0,127,259};
    struct gfx2_plan p={.dense=1,.put=EDGE_IFC};
    gfx2_band_shape(&r,&p);
    if (p.tile_w!=127 || p.tile_h!=129 || p.tile_bytes[2]!=16383) return 2;
    u32 i=0;
    struct gfx2_rect frag;
    while (gfx2_band_next(&r.ex.clip,&p,&i,&frag))
        if (frag.h!=(i==3 ? 1 : 129) || frag.y!=129*(int)(i-1)) return 2;
    return i==3 ? 0 : 2;
}

enum { WIDTH = 641, SOURCE = 4 * WIDTH };
static u32 source[8][SOURCE];
static u8 reference[2][WIDTH], output[2][WIDTH];
static struct gfx2_rect gets[6], puts[6];
static u32 shapes_seen[2];

static struct gfx2_adapter *dev;
static u8 pixels[3][32], dirty;
static u8 planar_pixels[101][640];
static u32 reads, writes, completed, waits, refused, attempts, queries, pending;
static int inject;
int gfx2_binding_get(struct gfx2_adapter *a, u32 h, struct gfx2_binding **out)
{ *out=&a->head[h].binding; return 0; }
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r)
{
    if (ctx!=&dev->head[0].binding) damaged=1;
    if (dev->head[0].binding.screen.ctx==output) {
        if (dirty>=writes || r->x!=puts[dirty].x || r->y!=puts[dirty].y ||
            r->w!=puts[dirty].w || r->h!=puts[dirty].h) damaged=1;
        ++dirty;
        return;
    }
    if (dev->head[0].binding.screen.ctx==planar_pixels) {
        if (r->x || r->w!=400 || r->y+r->h!=101-dirty) damaged=1;
        dirty+=r->h;
        return;
    }
    if (r->y || r->h!=1) damaged=1;
    dirty |= ((1u<<r->w)-1)<<r->x;
}
static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    if (ctx==planar_pixels) {
        if (r->x!=(write ? 0 : 120) || r->w!=400 || pitch!=400 ||
            r->y<0 || r->y+r->h>101) return OS32_ERR_INVAL;
        for (int y=0;y<r->h;++y) {
            u8 *row=planar_pixels[r->y+y]+r->x;
            if (write) {
                for (u32 x=0;x<pitch;++x) row[x]=p[y*pitch+x]&15;
            } else kmemcpy(p+y*pitch,row,pitch);
        }
        return 0;
    }
    if (r->x<0 || r->x+r->w>6 || r->y || r->h!=1 || pitch!=(u32)r->w) return OS32_ERR_INVAL;
    if (write) {
        if (++attempts==2 && inject) return inject;
        ++writes;
        kmemcpy(pixels[2]+r->x,p,pitch);
    } else {
        ++reads;
        kmemcpy(p,pixels[2]+r->x,pitch);
    }
    return 0;
}
static int accept(void *ctx, const struct gfx2_exec *e)
{
    if (e->op->op==GFX2_OP_READBACK) {
        if (e->src->fmt==GFX2_FMT_XRGB8888 &&
            (queries || e->clip.w!=2048 || e->clip.h!=1 || e->cpu_pitch!=8192))
            return OS32_ERR_INVAL;
        queries|=1;
        return 0;
    }
    if (e->op->op!=GFX2_OP_HOSTDATA) return OS32_ERR_NOSYS;
    queries|=2;
    return refused ? OS32_ERR_NOSYS : 0;
}
static int get(void *ctx, const struct gfx2_exec *e, u8 *p)
{
    if (e->src->last_write || pending) damaged=1;
    ++reads;
    for (int y=0; y<e->clip.h; ++y)
        kmemcpy(p+y*e->cpu_pitch,pixels[e->src->sid-1]+(e->clip.y+y)*8+e->clip.x,e->clip.w);
    return 0;
}
static int put(void *ctx, const struct gfx2_exec *e, u32 f)
{
    if (e->dst->last_read || pending) damaged=1;
    pending=f;
    ++writes;
    for (int y=0; y<e->clip.h; ++y)
        kmemcpy(pixels[e->dst->sid-1]+(e->clip.y+y)*8+e->clip.x,e->cpu+y*e->cpu_pitch,e->clip.w);
    return 0;
}
static int marker(void *ctx,u32 f,u32 dl) { return 0; }
static int ok(void *ctx) { return 0; }
static int state(void *ctx,u32 *done,u32 *failed) { *done=completed; *failed=0; return 0; }
static int wait(void *ctx,u32 f,u32 dl) { completed=f; pending=0; ++waits; return 0; }
static int head(void *ctx, u32 h, GFX2_HeadInfo *out)
{ *out=(GFX2_HeadInfo){.attached=1}; return 0; }
static const GfxBackendV2 backend={.enum_head=head,.check=accept,.emit=put,.readback=get,.kick=ok,.stop=ok,
    .fence_emit=marker,.fence_wait=wait,.fence_state=state};
static const struct native_ops native={.rows=rows};

static void setup(void)
{
    dev=&gfx2_adapters[0];
    *dev=(struct gfx2_adapter){.flags=GFX2_AF_ACTIVE,.be=&backend,.v1=&trident,.gen=1,.heads=1,
        .provider=display_provider_for(&trident)};
    dev->head[0].binding=(struct gfx2_binding){.ops=&native,.screen={.display_fmt=1,.transfer_fmt=1}};
    for (unsigned i=1; i<=3; ++i)
        gfx2_surfs[i]=(struct gfx2_surf){.sid=i,.state=GFX2_ST_IDLE,.owner=app.owner,
            .fmt=GFX2_FMT_INDEX8,.w=6,.h=4,.pitch=8,.bytes=32,.pool=GFX2_POOL_VRAM,.gpu_off=i*32};
    dirty=reads=writes=attempts=queries=completed=waits=refused=pending=denied=inject=0;
    kmemset(pixels,0x45,sizeof(pixels));
}
static int run(const GFX2_ExtHeader *h)
{
    int rc=gfx2_extended(0,dev->gen,h);
    if (live || damaged || pending) return OS32_ERR_INVAL;
    return rc;
}

static int dependencies(void)
{
    setup();
    GFX2_MaskedRop m={.h={1,sizeof(m)},.planemask=15,.op={.op=GFX2_OP_FILL,.dst=3,
        .dw=6,.dh=2,.fg.v=10,.rop=GFX2_ROP_PATCOPY}};
    refused=1;
    if (run(&m.h)!=OS32_ERR_NOSYS || queries!=3 || reads || writes || dev->fence.issued ||
        pixels[2][0]!=0x45 || dev->state!=GFX2_AD_OK) return 3;
    refused=0;
    gfx2_surfs[3].last_write=1;
    gfx2_surfs[3].last_read=dev->fence.issued=2;
    if (run(&m.h) || reads!=1 || writes!=1 || waits!=3 || completed!=3 ||
        pixels[2][0]!=0x4a || pixels[2][13]!=0x4a || pixels[2][6]!=0x45) return 4;

    setup();
    GFX2_Composite c={.h={2,sizeof(c)},.src=3,.dst=3,.w=6,.hgt=3,.dy=1,.rule=GFX2_RULE_SRC};
    for (unsigned y=0; y<4; ++y) for (unsigned x=0; x<6; ++x) pixels[2][8*y+x]=1+y;
    for (denied=1;denied<=3;++denied)
        if (run(&c.h)!=OS32_ERR_NOSPC || reads || writes || dev->fence.issued ||
            pixels[2][24]!=4 || dev->state!=GFX2_AD_OK) return 5;
    denied=0;
    for (unsigned i=0;i<256;++i) gfx2_pal[i]=0x010101*i;
    if (run(&c.h) || reads!=1 || writes!=1 || pixels[2][8]!=1 || pixels[2][24]!=3) return 5;
    return 0;
}

static int stretch_check(void *ctx, const struct gfx2_exec *e)
{
    if (e->op->op != GFX2_OP_READBACK) return OS32_ERR_NOSYS;
    const struct gfx2_rect *r = &e->clip;
    if (e->cpu || e->src != &gfx2_surfs[1] || e->op->src != 1 || e->op->flags ||
        e->op->sx != r->x || e->op->sy != r->y || e->op->sw != r->w || e->op->sh != r->h ||
        e->cpu_pitch != 4u*r->w || e->op->pitch != e->cpu_pitch ||
        (r->w != 1278 && r->w != 2) || r->h != 2) return OS32_ERR_INVAL;
    ++shapes_seen[r->w == 2];
    return r->w == 2 ? inject : 0;
}

static int stretch_get(void *ctx, const struct gfx2_exec *e, u8 *buf)
{
    const struct gfx2_rect *r = &e->clip;
    if (reads >= 6 || e->op->op != GFX2_OP_READBACK || e->op->flags ||
        e->src != &gfx2_surfs[1] || e->op->src != 1 || e->cpu != buf ||
        e->op->sx != r->x || e->op->sy != r->y || e->op->sw != r->w || e->op->sh != r->h ||
        e->op->pitch != 4u*r->w || e->cpu_pitch != e->op->pitch ||
        r->x < 0 || r->y < 0 || r->x+r->w > SOURCE || r->y+r->h > 8 ||
        r->h*e->cpu_pitch > sizes[0]) return OS32_ERR_INVAL;
    gets[reads++] = *r;
    for (int y=0; y<r->h; ++y)
        kmemcpy(buf+y*e->cpu_pitch, &source[r->y+y][r->x], e->cpu_pitch);
    return 0;
}

static int stretch_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    if (!write || writes >= 6 || r->x < 0 || r->x+r->w > WIDTH ||
        r->y < 0 || r->y >= 2 || r->h != 1 || pitch != (u32)r->w) return OS32_ERR_INVAL;
    puts[writes++] = *r;
    kmemcpy(&output[r->y][r->x], p, pitch);
    return 0;
}

static int unsupported(void *ctx, const struct gfx2_exec *e, u32 *how)
{
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}

static int stretch(void)
{
    static const struct native_ops draw = {.check_native=unsupported,.rows=stretch_rows};
    static const GfxBackendV2 model = {.enum_head=head,.check=stretch_check,.readback=stretch_get,
        .kick=ok,.stop=ok,.fence_state=state};
    setup();
    dev->be = &model;
    dev->head[0].binding.ops = &draw;
    dev->head[0].binding.screen.ctx = output;
    for (unsigned i=0; i<256; ++i) gfx2_pal[i]=i*0x010101;
    for (unsigned y=0; y<8; ++y) for (unsigned x=0; x<SOURCE; ++x)
        source[y][x]=((x*7+y*13)&255)*0x010101;
    struct gfx2_surf *s=&gfx2_surfs[1], *d=&gfx2_surfs[2], *b=&gfx2_surfs[3];
    s->fmt=GFX2_FMT_XRGB8888;
    s->w=SOURCE; s->h=8; s->pitch=4*SOURCE; s->bytes=sizeof(source);
    s->pool=d->pool=b->pool=GFX2_POOL_SYSMEM;
    s->kva=(u8 *)source; d->kva=(u8 *)reference;
    d->w=b->w=d->pitch=b->pitch=WIDTH;
    d->h=b->h=2; d->bytes=b->bytes=sizeof(output);
    b->role=GFX2_ROLE_DRAW;
    GFX2_Op op={.op=GFX2_OP_STRETCH,.flags=GFX2_F_FILTER,.rop=GFX2_ROP_SRCCOPY,
        .src=1,.dst=2,.sw=SOURCE,.sh=8,.dw=WIDTH,.dh=2};
    u32 done, fence;
    if (gfx2_submit(0,&op,1,dev->gen,&done,&fence) || done!=1 || fence) return 9;
    s->pool=GFX2_POOL_VRAM; s->kva=NULL; op.dst=3;
    const int errors[]={OS32_ERR_NOSYS,OS32_ERR_NOSPC,OS32_ERR_IO,0};
    for (unsigned i=0; i<4; ++i) {
        inject=errors[i];
        u32 how=99;
        shapes_seen[0]=shapes_seen[1]=0;
        if (gfx2_check_actual(0,dev->gen,&op,&how)!=(inject==OS32_ERR_NOSYS ? 0 : inject) ||
            how!=(inject==OS32_ERR_NOSYS ? GFX2_HOW_NOSUPPORT : inject ? 99 : GFX2_HOW_SW) ||
            shapes_seen[0]!=1 || shapes_seen[1]!=1 || reads || writes || live) return 9;
        shapes_seen[0]=shapes_seen[1]=0;
        if (gfx2_submit(0,&op,1,dev->gen,&done,&fence)!=inject || done!=!inject || fence ||
            shapes_seen[0]!=1 || shapes_seen[1]!=1 || live || damaged || dev->state!=GFX2_AD_OK ||
            (inject && (reads || writes || dirty))) return 9;
    }
    if (reads!=6 || writes!=6 || dirty!=6 || sizes[0]!=10224) return 9;
    for (int i=0; i<6; ++i) {
        int x=i%3, y=i/3;
        if (gets[i].x!=1+x*1280 || gets[i].y!=1+y*4 || gets[i].w!=(x==2 ? 2 : 1278) ||
            gets[i].h!=2 || puts[i].x!=x*320 || puts[i].y!=y ||
            puts[i].w!=(x==2 ? 1 : 320) || puts[i].h!=1) return 9;
    }
    for (int y=0; y<2; ++y) for (int x=0; x<WIDTH; ++x)
        if (output[y][x]!=reference[y][x]) return 9;
    return 0;
}

static int wide_query(void)
{
    setup();
    struct gfx2_surf *s=&gfx2_surfs[1];
    s->fmt=GFX2_FMT_XRGB8888;
    s->w=4096; s->h=1024; s->pitch=16384; s->bytes=s->pitch*s->h;
    GFX2_Op op={.op=GFX2_OP_READBACK,.src=1,.sw=s->w,.sh=s->h,.pitch=s->pitch,
        .data=(uptr)arena};
    u32 how=0;
    if (gfx2_check_actual(0,dev->gen,&op,&how) || how!=GFX2_HOW_HW ||
        queries!=1 || reads || writes) return 8;
    return 0;
}

static int planar_copy(void)
{
    setup();
    struct gfx2_surf *d=&gfx2_surfs[3];
    d->role=GFX2_ROLE_DRAW;
    d->pool=GFX2_POOL_SYSMEM;
    d->fmt=GFX2_FMT_PLANAR4;
    d->w=640; d->h=200; d->pitch=80; d->bytes=4*80*200;
    dev->head[0].binding.screen.display_fmt=0;
    dev->head[0].binding.screen.ctx=planar_pixels;
    for (int y=0;y<=100;++y) for (int x=0;x<640;++x)
        planar_pixels[y][x]=(x+y)&15;
    GFX2_MaskedRop m={.h={1,sizeof(m)},.planemask=15,.op={.op=GFX2_OP_COPY,.src=3,.dst=3,
        .sx=120,.dy=1,.dw=400,.sw=400,.dh=100,.sh=100,.rop=GFX2_ROP_SRCCOPY}};
    if (run(&m.h) || dirty!=100) return 7;
    for (int y=0;y<=100;++y) for (int x=0;x<640;++x) {
        int original=y && x<400 ? x+120+y-1 : x+y;
        if (planar_pixels[y][x]!=(original&15)) return 7;
    }
    return 0;
}

static int sparse(int over, int error, int planar, int (*issue)(const GFX2_ExtHeader *))
{
    setup();
    inject=error;
    if (over) for (unsigned i=0;i<256;++i) gfx2_pal[i]=0x010101*i;
    struct gfx2_surf *s=&gfx2_surfs[1], *d=&gfx2_surfs[3];
    d->role=GFX2_ROLE_DRAW;
    s->pool=d->pool=GFX2_POOL_SYSMEM;
    s->kva=pixels[0];
    if (planar) {
        dev->head[0].binding.screen.display_fmt=0;
        d->fmt=GFX2_FMT_PLANAR4;
    }
    for (int x=0;x<6;++x) {
        pixels[0][x]=(x==0 || x==5) ? 7 : 0;
        pixels[2][x]=2;
    }
    GFX2_MaskedRop m={.h={1,sizeof(m)},.planemask=255,.op={.op=GFX2_OP_COPY,.src=1,.dst=3,
        .dw=6,.sw=6,.dh=1,.sh=1,.flags=GFX2_F_SRCKEY,.rop=GFX2_ROP_SRCCOPY}};
    GFX2_Composite c={.h={2,sizeof(c)},.src_kind=GFX2_SRC_SOLID,.solid=0xff070707,
        .dst=3,.mask=2,.mask_kind=GFX2_MASK_A8,.w=6,.hgt=1,.rule=GFX2_RULE_OVER};
    gfx2_surfs[2].fmt=GFX2_FMT_A8;
    gfx2_surfs[2].pool=GFX2_POOL_SYSMEM;
    gfx2_surfs[2].kva=pixels[1];
    /* At coverage 128, gray 7 OVER gray 2 gives 5 once and 6 on replay. */
    for (int x=0;x<6;++x) pixels[1][x]=pixels[0][x] ? 128 : 0;
    if (planar) {
        m.op.src=3;
        m.op.skey.v=m.op.skey.x=2;
        pixels[2][0]=pixels[2][5]=7;
    }
    if (issue(over ? &c.h : &m.h)!=(error ? OS32_ERR_IO : 0) ||
        dev->state!=(error ? GFX2_AD_LOST : GFX2_AD_OK) || attempts!=2 ||
        reads!=(unsigned)(over || planar) || writes!=(error ? 1u : 2u) || dirty!=(error ? 1 : 33)) return 6;
    int drawn=over ? 5 : 7;
    for (int x=0;x<8;++x)
        if (pixels[2][x]!=(x>=6 ? 0x45 : x==0 || (x==5 && !error) ? drawn : 2)) return 6;
    return 0;
}

#ifndef GFX2_GX_EXTENDED_FIXTURE
int probe(void)
{
    static const GfxMode mode={.width=640,.height=480,.format=GFX2_FMT_INDEX8};
    trident.modes=&mode; trident.mode_count=1;
    int rc=shapes();
    if (!rc) rc=dependencies();
    if (!rc) rc=planar_copy();
    if (!rc) rc=wide_query();
    if (!rc) rc=stretch();
    const int errors[]={0,OS32_ERR_NOSYS,OS32_ERR_NOSPC,OS32_ERR_IO};
    for (int i=0;!rc && i<4;++i) {
        rc=sparse(0,errors[i],0,run);
        if (!rc) rc=sparse(1,errors[i],0,run);
    }
    return rc ? rc : sparse(0,0,1,run);
}
#endif
