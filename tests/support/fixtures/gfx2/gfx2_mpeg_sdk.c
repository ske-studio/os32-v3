/* D6 §5: real GX queue, byte-addressed surfaces with guarded rows. */
#include "userland/lib/gfx/v2/mpeg_int.h"

enum { PITCH=24, HEIGHT=32, GUARD=0xa5 };
static struct surface {
    GFX2_SurfaceDesc d;
    u8 data[HEIGHT][PITCH];
    int locked;
} surfaces[7];
static u8 expected[4][HEIGHT][PITCH];
static u32 generation=7, descs, locks, submits, adapters, held[3], depth;
static int bad;
enum scenario { NORMAL, PENDING, SINGLE, SOFTWARE, UNRESOLVED, INVALID };
static enum scenario scenario;
static const char *events;

static void observe(char event)
{
    if (!events) return;
    if (*events!=event) bad=1;
    else ++events;
}

static int identity(u32 *a,u32 *l,u32 *g) { *a=*l=*g=1; return 0; }
static int adapter(u32 a,u32 *g) { ++adapters; *g=generation; return 0; }
static int desc(u32 sid,GFX2_SurfaceDesc *d)
{
    ++descs;
    if (!sid || sid>6) return OS32_ERR_INVAL;
    *d=surfaces[sid].d;
    return 0;
}
static int lock(u32 sid,u32 flags,void **va,u32 *pitch)
{
    observe(sid==1 ? 'D' : 'R');
    ++locks;
    if (!sid || sid>6 || depth>=3) return OS32_ERR_INVAL;
    if (surfaces[sid].locked) return OS32_ERR_BUSY;
    if (flags!=(sid<=3 ? 0 : GFX2_LOCK_READONLY)) bad=1;
    held[depth++]=sid;
    surfaces[sid].locked=1;
    *va=surfaces[sid].data;
    *pitch=PITCH;
    return 0;
}
static int unlock(u32 sid)
{
    if (!depth || held[--depth]!=sid) bad=1;
    surfaces[sid].locked=0;
    return 0;
}
static int submit(u32 a,const GFX2_Op *ops,u32 n,u32 ag,u32 *done,u32 *f)
{
    ++submits;
    if (scenario!=NORMAL) {
        *done=1;
        *f=0;
        if (n>1) {
            observe('B');
            if (n!=(scenario==INVALID ? 2 : 3) || ops[0].dx || ops[1].dx!=1) bad=1;
            *f=11;
            // As in gfx2_mpeg_prefix, the second emit rejects a validated FILL.
            if (ops[1].dw!=1 || ops[1].dh!=1) bad=1;
            return scenario==INVALID ? OS32_ERR_INVAL : OS32_ERR_NOSYS;
        }
        if (ops->dx==1) observe('S');
        else {
            observe('T');
            if (ops->dx!=(scenario==PENDING ? 0 : 2)) bad=1;
            *f=12;
        }
        return 0;
    }
    *done=n;
    *f=0;
    return 0;
}
static int wait(u32 a,u32 f,u32 dl)
{
    observe(f==11 ? 'W' : 'F');
    if (f!=11 && f!=12) bad=1;
    if (f==12 || scenario==INVALID) surfaces[4].data[0][0]=93;
    return 0;
}

static int actual(u32 a,u32 ag,const GFX2_Op *op,u32 *how)
{
    observe('C');
    if (op->dx!=1) bad=1;
    *how=scenario==SINGLE ? GFX2_HOW_SW : GFX2_HOW_NOSUPPORT;
    return 0;
}

int gx_op_fallback(GX *g,const GFX2_Op *op)
{
    observe('A');
    if (op->dx!=1) bad=1;
    return scenario==SOFTWARE ? 0 : OS32_ERR_NOSYS;
}

static KernelAPI api = {
    .caller_identity=identity, .gfx2_adapter_gen=adapter, .gfx2_surface_desc=desc,
    .gfx2_lock=lock, .gfx2_unlock=unlock, .gfx2_submit=submit,
    .gfx2_fence_wait=wait, .gfx2_check_actual=actual
};
KernelAPI *kapi=&api;
static int enter(u32 mode,u32 *a,u32 *ag) { *a=0; *ag=generation; return 0; }
static int session(u32 a,GFX2_SessionInfo *s)
{
    *s=(GFX2_SessionInfo){.adapter_gen=generation};
    return 0;
}
static int caps(u32 a,GFX2_Caps *c,u32 n) { *c=(GFX2_Caps){.heads=1}; return 0; }
static int head(u32 a,u32 h,GFX2_HeadInfo *i) { *i=(GFX2_HeadInfo){.attached=1}; return 0; }
static int screen(u32 a,u32 h,u32 role,u32 *sid) { *sid=1; return 0; }
static const WmGfx wm = {
    .version=1, .size=sizeof(WmGfx), .display_enter=enter, .adapter_gen=adapter,
    .caps=caps, .head_info=head, .session_info=session, .screen_surface=screen,
    .surface_desc=desc, .lock=lock, .unlock=unlock
};

static Block block(u32 fmt,u32 w,u32 h,int inter)
{
    Block c={.h={6,412},.dst={.fmt=fmt,.w=w,.h=h},.stage=1,.coeff={9}};
    int n=fmt<=2 ? 1 : fmt==5 ? 2 : 3;
    for (int sid=1; sid<=6; ++sid) {
        int i=(sid-1)%3;
        u32 rows=i ? (h+1)/2 : h;
        surfaces[sid].d=(GFX2_SurfaceDesc){
            .sid=sid,.gen=9,.w=i ? (w+1)/2 : w,.h=rows,.pitch=PITCH,.bytes=PITCH*rows,
            .fmt=fmt==5 && i ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8,.pool=GFX2_POOL_SYSMEM
        };
        for (int y=0; y<HEIGHT; ++y)
            for (int x=0; x<PITCH; ++x) {
                surfaces[sid].data[y][x]=sid<=3 ? GUARD : 100;
                if (sid<=3) expected[sid][y][x]=GUARD;
            }
    }
    for (int i=0; i<n; ++i) c.dst.p[i]=(GFX2_VideoRef){i+1,9};
    if (inter) {
        c.pred=GFX2_MPEG_PRED_FRAME;
        c.src[0]=c.dst;
        for (int i=0; i<n; ++i) c.src[0].p[i].sid+=3;
        c.tap[0][0].ref=1;
    }
    return c;
}

static int changed(void)
{
    for (int sid=1; sid<=3; ++sid)
        for (int y=0; y<HEIGHT; ++y)
            for (int x=0; x<PITCH; ++x)
                if (surfaces[sid].data[y][x]!=expected[sid][y][x]) return 1;
    return bad || depth;
}

static int pair(GX *g,Block *c,int query,int run)
{
    c->check=1;
    int q=gfx2_mpeg_block(g,c);
    c->check=0;
    int r=gfx2_mpeg_block(g,c);
    return q!=query || r!=run || changed();
}

static int boundaries(GX *g)
{
    Block c=block(3,16,16,0);
    g->closed=1;
    if (gfx2_mpeg_block(NULL,&c)!=OS32_ERR_INVAL ||
        gfx2_mpeg_block(g,&c)!=OS32_ERR_STALE) return 1;
    g->closed=0;
    if (gfx2_mpeg_block(g,NULL)!=OS32_ERR_INVAL) return 1;
    g->app=2;
    if (gfx2_mpeg_block(g,&c)!=OS32_ERR_STALE) return 1;
    g->app=1;
    if (gx_enqueue(g,(GFX2_Op){.op=GFX2_OP_FILL},NULL,0)) return 1;
    for (int fmt=1; fmt<=5; ++fmt) {
        c=block(fmt,16,16,0);
        if (fmt<=2 && pair(g,&c,0,OS32_ERR_NOSYS)) return 1;
        c.coeff[0]=8;
        if (pair(g,&c,OS32_ERR_INVAL,OS32_ERR_INVAL)) return 1;
    }
    if (adapters!=14 || descs || submits || locks) return 1;

    c=block(3,16,16,0);
    ++generation;
    if (pair(g,&c,OS32_ERR_STALE,OS32_ERR_STALE) || descs) return 2;
    --generation;
    --c.dst.p[2].gen;
    if (pair(g,&c,OS32_ERR_STALE,OS32_ERR_STALE) || locks || submits) return 2;

    c=block(3,8,8,0);
    c.block=1;
    surfaces[3].d.w++;
    if (pair(g,&c,OS32_ERR_INVAL,OS32_ERR_INVAL)) return 3;
    surfaces[3].d.w--;
    if (pair(g,&c,1,0) || locks || submits || g->queue->count!=1) return 3;

    c=block(3,16,16,0);
    c.check=1;
    if (gfx2_mpeg_block(g,&c)!=1 || changed() || locks || submits) return 4;
    surfaces[2].d.pool=GFX2_POOL_VRAM;
    if (pair(g,&c,0,OS32_ERR_NOSYS)) return 4;
    surfaces[2].d.pool=GFX2_POOL_SYSMEM;
    surfaces[2].d.usage=GFX2_USE_SCANOUT;
    if (pair(g,&c,0,OS32_ERR_NOSYS) || locks || submits || g->queue->count!=1) return 4;
    return 0;
}

static void square(int offset,u8 value)
{
    for (int y=0; y<8; ++y)
        for (int x=0; x<8; ++x) expected[1][y][offset+x]=value;
}

static int inter(GX *g)
{
    Block c=block(3,16,16,1);
    square(0,101);
    if (pair(g,&c,1,0)) return 1;
    c.block=1;
    c.coeff[0]=-9;
    square(8,99);
    return pair(g,&c,1,0);
}

static int pixels(GX *g)
{
    Block c=block(3,16,16,0);
    c.stage=0;
    c.scale=2;
    for (int i=0; i<64; ++i) c.matrix[i]=16;
    c.coeff[0]=1024;
    square(0,128);
    if (pair(g,&c,1,0) || submits!=1) return 5;
    // §2: horizontal AC4 doubles to 128, sum stays odd. T[x][4] gives ±16.
    c.coeff[0]=1023;
    c.coeff[4]=64;
    for (int y=0; y<8; ++y)
        for (int x=0; x<8; ++x)
            expected[1][y][x]=(x%4==0 || x%4==3) ? 144 : 112;
    if (pair(g,&c,1,0)) return 5;
    if (inter(g)) return 6;
    c=block(3,16,16,1);
    c.coeff[0]=8;
    if (pair(g,&c,OS32_ERR_INVAL,OS32_ERR_INVAL)) return 6;
    for (int neg=0; neg<2; ++neg) {
        c.coeff[0]=neg ? -81 : 81;
        for (int y=0; y<8; ++y)
            for (int x=0; x<8; ++x) surfaces[4].data[y][x]=neg ? 5 : 250;
        square(0,neg ? 0 : 255);
        if (pair(g,&c,1,0)) return 6;
    }
    c=block(3,16,16,1);
    c.stage=2;
    c.coeff[0]=0;
    square(0,100);
    if (pair(g,&c,1,0)) return 7;

    for (int field=0; field<2; ++field) {
        for (int dct=0; dct<2; ++dct) {
            c=block(3,16,16,1);
            c.stage=2;
            c.coeff[0]=0;
            c.dct=dct;
            for (int part=0; part<2; ++part) {
                c.block=2*part;
                if (field) {
                    // §5: swap fields, leaving unused partitions zero for field DCT.
                    c.pred=GFX2_MPEG_PRED_FIELD;
                    int even=!dct || part==0;
                    c.tap[0][0]=(GFX2_MpegTap){even,even,0,0};
                    c.tap[1][0].ref=!dct || part==1;
                }
                for (int y=0; y<16; ++y)
                    for (int x=0; x<8; ++x) {
                        surfaces[4].data[y][x]=20+y;
                        if ((dct ? y%2 : y/8)==part)
                            expected[1][y][x]=20+(y^field);
                    }
                if (pair(g,&c,1,0)) return 8;
            }
        }
    }
    c=block(3,16,32,1);
    c.stage=2;
    c.coeff[0]=0;
    c.picture=c.dct=c.component=1;
    c.pred=GFX2_MPEG_PRED_SPLIT16X8;
    c.tap[0][0].parity=1;
    c.tap[1][0]=(GFX2_MpegTap){1,0,2,0};
    for (int y=0; y<16; ++y)
        for (int x=0; x<8; ++x) {
            surfaces[5].data[y][x]=8*y+x;
            if (!(y%2)) expected[2][y][x]=y<8 ? (y+1)*8+x : y*8+(x<7 ? x+1 : 7);
        }
    if (pair(g,&c,1,0)) return 8;
    for (int fmt=3; fmt<=5; ++fmt) {
        c=block(fmt,19,19,1);
        c.component=c.mbx=c.mby=1;
        int sid=fmt==4 ? 3 : 2;
        for (int y=8; y<10; ++y)
            for (int x=8; x<10; ++x) {
                int b=fmt==5 ? x*2 : x;
                surfaces[sid+3].data[y][b]=y*10+x;
                expected[sid][y][b]=y*10+x+1;
            }
        if (pair(g,&c,1,0)) return 9;
    }
    return 0;
}

static Block zero(void)
{
    Block c=block(3,16,16,1);
    c.stage=GFX2_MPEG_STAGE_ZERO;
    c.coeff[0]=0;
    return c;
}

static int prior(GX *g,enum scenario test,const char *order)
{
    Block c=zero();
    surfaces[4].data[0][0]=17;
    scenario=test;
    events=order;
    int n=test==PENDING ? 1 : test==INVALID ? 2 : 3;
    for (int i=0; i<n; ++i) {
        GFX2_Op op={.op=GFX2_OP_FILL,.dst=4,.rop=GFX2_ROP_PATCOPY,.fg.v=93,
                    .dx=i,.dw=1,.dh=1};
        if (gx_enqueue(g,op,NULL,0)) return 1;
    }
    int rc=gfx2_mpeg_block(g,&c);
    if (g->queue->count) return 1;
    if (test==UNRESOLVED) return rc!=OS32_ERR_NOSYS || *events || changed();
    if (test==INVALID) {
        if (rc!=OS32_ERR_INVAL || changed() || *events!='W') return 1;
        rc=gfx2_mpeg_block(g,&c);
    }
    square(0,100);
    expected[1][0][0]=93;
    return rc || *events || changed();
}

static int ownership(GX *g)
{
    // Batch, Wait, Check (361), Single submit or Application fallback,
    // Tail, Final wait, Destination and Reference locks.
    if (prior(g,PENDING,"TFDR")) return 11;
    if (prior(g,SINGLE,"BWCSTFDR") || prior(g,SOFTWARE,"BWCATFDR")) return 12;
    if (prior(g,UNRESOLVED,"BWCA")) return 13;
    if (prior(g,INVALID,"BWDR")) return 14;
    scenario=NORMAL;
    events="DR";
    Block c=zero();
    c.picture=2;
    c.dct=1;
    c.pred=GFX2_MPEG_PRED_DUAL_PRIME;
    c.src[1]=c.dst;
    c.tap[0][0].parity=1;
    c.tap[0][1].ref=2;
    for (int j=0; j<8; ++j) {
        for (int x=0; x<16; ++x)
            expected[1][2*j][x]=surfaces[1].data[2*j][x]=60+2*j;
        for (int x=0; x<8; ++x) expected[1][2*j+1][x]=80+j;
    }
    if (gfx2_mpeg_block(g,&c) || *events || changed()) return 15;

    events=NULL;
    c=zero();
    void *va;
    u32 pitch;
    if (lock(4,GFX2_LOCK_READONLY,&va,&pitch)) return 16;
    events="DR";
    if (gfx2_mpeg_block(g,&c)!=OS32_ERR_BUSY || *events || depth!=1) return 16;
    events=NULL;
    if (lock(1,0,&va,&pitch) || unlock(1) || unlock(4) || changed()) return 16;
    return 0;
}

void _start(void)
{
    static struct gx_queue queue;
    GX g={.api=&api,.owner=&g,.queue=&queue,.ag=7,.app=1,.ledger=1,.generation=1};
    int rc=boundaries(&g);
    if (!rc) rc=pixels(&g);
    if (!rc) rc=ownership(&g);
    GX *resident;
    if (!rc && (gx_enter_wm(&wm,0,&resident) || inter(resident))) rc=10;
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
