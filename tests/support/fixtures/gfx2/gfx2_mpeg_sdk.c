/* D6 §5: real GX queue, byte-addressed surfaces with guarded rows. */
#include "userland/lib/gfx/v2/mpeg_int.h"

enum { PITCH=72, HEIGHT=64, GUARD=0xa5 };
static struct surface {
    GFX2_SurfaceDesc d;
    u8 data[HEIGHT][PITCH];
    int locked;
} surfaces[14];
static u8 expected[4][HEIGHT][PITCH];
static u32 generation=7, descs, locks, submits, adapters, held[9], depth;
static int bad, diagnosing, shader, scratch, checks, created;
static int caps(u32 a,GFX2_Caps *c,u32 n);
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
    if (!sid || sid>13) return OS32_ERR_INVAL;
    *d=surfaces[sid].d;
    return 0;
}
static int lock(u32 sid,u32 flags,void **va,u32 *pitch)
{
    observe(sid<=3 ? 'D' : 'R');
    ++locks;
    if (!sid || sid>13 || depth>=9) return OS32_ERR_INVAL;
    if (surfaces[sid].locked) return OS32_ERR_BUSY;
    if (!diagnosing && flags!=(sid<=3 ? 0 : GFX2_LOCK_READONLY)) bad=1;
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
    if (diagnosing && (n!=1 || ops->op!=GFX2_OP_FILL || ops->dx || ops->dy ||
                       ops->dw!=8 || ops->dh!=8 || ops->fg.v!=1)) bad=1;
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

static int extended(u32 a,u32 ag,const GFX2_ExtHeader *cmd);
static int ext_caps(u32 a,u32 ag,u32 code,GFX2_ExtCaps *out)
{
    *out=(GFX2_ExtCaps){.now_sw=1,.exact=1};
    return 0;
}

static KernelAPI api = {
    .gfx2_caps=caps, .gfx2_extended=extended, .gfx2_ext_caps=ext_caps, .caller_identity=identity, .gfx2_adapter_gen=adapter, .gfx2_surface_desc=desc,
    .gfx2_lock=lock, .gfx2_unlock=unlock, .gfx2_submit=submit,
    .gfx2_fence_wait=wait, .gfx2_check_actual=actual
};
KernelAPI *kapi=&api;
static int enter(u32 mode,u32 *a,u32 *ag) { *a=0; *ag=generation; return 0; }
static int session(u32 a,GFX2_SessionInfo *s)
{
    *s=(GFX2_SessionInfo){.adapter_gen=generation,.transfer_fmt=GFX2_FMT_INDEX8,.colors=256};
    return 0;
}
static int caps(u32 a,GFX2_Caps *c,u32 n) { *c=(GFX2_Caps){.heads=1,.ps_version=shader}; return 0; }
static int head(u32 a,u32 h,GFX2_HeadInfo *i) { *i=(GFX2_HeadInfo){.attached=1}; return 0; }
static int screen(u32 a,u32 h,u32 role,u32 *sid) { *sid=1; return 0; }
static const WmGfx wm = {
    .extended=extended, .version=1, .size=sizeof(WmGfx), .display_enter=enter, .adapter_gen=adapter,
    .caps=caps, .head_info=head, .session_info=session, .screen_surface=screen,
    .surface_desc=desc, .lock=lock, .unlock=unlock
};

struct input {
    GFX2_MpegHead head;
    GFX2_MpegItem item;
    u32 level[7];
};

static struct input block(u32 fmt,u32 w,u32 h,int inter)
{
    struct input c={.head={.dst={.fmt=fmt,.w=w,.h=h},.dc_precision=3},
                    .item={.scale=1,.cbp=inter ? 32 : 63,.n={1}},
                    .level={GFX2_MPEG_WORD(0,9)}};
    for (int i=0; i<64; ++i) c.head.matrix[0][i]=c.head.matrix[1][i]=16;
    if (!inter) for (int b=1; b<6; ++b) c.item.n[b]=1;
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
    for (int i=0; i<n; ++i) c.head.dst.p[i]=(GFX2_VideoRef){i+1,9};
    if (inter) {
        c.item.pred=GFX2_MPEG_PRED_FRAME;
        c.head.src[0]=c.head.dst;
        for (int i=0; i<n; ++i) c.head.src[0].p[i].sid+=3;
        c.item.tap[0][0].ref=1;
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

static int run(GX *g,const struct input *c)
{
    return gfx2_mpeg_items(g,&c->head,&c->item,1,c->level);
}

static int pixels_match(GX *g,const struct input *c)
{
    return run(g,c)!=GFX2_HOW_SW || changed();
}

static int boundaries(GX *g)
{
    struct input c=block(3,16,16,0);
    g->closed=1;
    if (run(NULL,&c)!=OS32_ERR_INVAL ||
        run(g,&c)!=OS32_ERR_STALE) return 1;
    g->closed=0;
    if (gfx2_mpeg_items(g,NULL,NULL,1,NULL)!=OS32_ERR_INVAL) return 1;
    g->app=2;
    if (run(g,&c)!=OS32_ERR_STALE) return 1;
    g->app=1;
    if (gx_enqueue(g,(GFX2_Op){.op=GFX2_OP_FILL},NULL,0)) return 1;
    for (int fmt=1; fmt<=2; ++fmt) {
        c=block(fmt,16,16,0);
        if (run(g,&c)!=OS32_ERR_NOSYS || changed()) return 1;
    }
    if (adapters!=3 || descs || submits || locks) return 1;
    c=block(3,16,16,0);
    ++generation;
    if (run(g,&c)!=OS32_ERR_STALE || descs) return 2;
    --generation;
    --c.head.dst.p[2].gen;
    if (run(g,&c)!=OS32_ERR_STALE || locks || submits!=1 || changed()) return 2;
    c=block(3,16,16,0);
    surfaces[3].d.w++;
    if (run(g,&c)!=OS32_ERR_INVAL || changed()) return 3;
    surfaces[3].d.w--;
    surfaces[2].d.usage=GFX2_USE_SCANOUT;
    if (run(g,&c)!=OS32_ERR_NOSYS || changed() || locks || submits!=1) return 4;
    return 0;
}

/* Expected constant prediction or intra background in one coded MB. */
static void background(const struct input *c,u8 value)
{
    for (int sid=1; sid<=(c->head.dst.fmt==5 ? 2 : 3); ++sid) {
        int w=sid==1 || c->head.dst.fmt==5 ? 16 : 8, h=sid==1 ? 16 : 8;
        for (int y=0; y<h; ++y)
            for (int x=0; x<w; ++x)
                expected[sid][c->head.picture ? 2*y+c->head.picture-1 : h*c->item.mby+y][w*c->item.mbx+x]=value;
    }
}

static void square(int offset,u8 value)
{
    for (int y=0; y<8; ++y)
        for (int x=0; x<8; ++x) expected[1][y][offset+x]=value;
}

static int inter(GX *g)
{
    struct input c=block(3,16,16,1);
    c.item.cbp=48;
    c.item.n[1]=1;
    c.level[1]=GFX2_MPEG_WORD(0,-9);
    background(&c,100);
    square(0,101);
    square(8,99);
    return pixels_match(g,&c);
}

static int pixels(GX *g)
{
    struct input c=block(3,16,16,0);
    c.item.scale=2;
    c.level[0]=GFX2_MPEG_WORD(0,1024);
    background(&c,0);
    square(0,128);
    if (pixels_match(g,&c) || submits!=1) return 5;
    // §2: horizontal AC4 doubles to 128, sum stays odd. T[x][4] gives ±16.
    c.level[0]=GFX2_MPEG_WORD(0,1023);
    c.item.n[0]=2;
    c.level[1]=GFX2_MPEG_WORD(4,64);
    for (int y=0; y<8; ++y)
        for (int x=0; x<8; ++x)
            expected[1][y][x]=(x%4==0 || x%4==3) ? 144 : 112;
    if (pixels_match(g,&c)) return 5;
    if (inter(g)) return 6;
    c=block(3,16,16,1);
    c.level[0]=GFX2_MPEG_WORD(0,8);
    background(&c,100);
    square(0,101);
    if (pixels_match(g,&c)) return 6;
    for (int neg=0; neg<2; ++neg) {
        c.level[0]=GFX2_MPEG_WORD(0,neg ? -81 : 81);
        for (int y=0; y<8; ++y)
            for (int x=0; x<8; ++x) surfaces[4].data[y][x]=neg ? 5 : 250;
        square(0,neg ? 0 : 255);
        if (pixels_match(g,&c)) return 6;
    }
    c=block(3,16,16,1);
    c.item.cbp=0; c.item.n[0]=0;
    background(&c,100);
    if (pixels_match(g,&c)) return 7;

    // The four samples at the origin sum to 402. Only this window includes (0,0).
    c.item.tap[0][0].dx=c.item.tap[0][0].dy=1;
    surfaces[4].data[0][0]=102;
    expected[1][0][0]=101;
    if (pixels_match(g,&c)) return 6;

    // Field DCT places block 0 on the even rows of the frame.
    c=block(3,16,16,1);
    c.item.dct=1;
    background(&c,100);
    for (int y=0; y<16; y+=2)
        for (int x=0; x<8; ++x) expected[1][y][x]=101;
    if (pixels_match(g,&c)) return 8;

    for (int field=0; field<2; ++field) {
        for (int dct=0; dct<2; ++dct) {
            c=block(3,16,16,1);
            c.item.cbp=0; c.item.n[0]=0;
            c.item.dct=dct;
            background(&c,100);
            if (field) {
                c.item.pred=GFX2_MPEG_PRED_FIELD;
                c.item.tap[0][0].parity=1;
                c.item.tap[1][0].ref=1;
            }
            for (int y=0; y<16; ++y)
                for (int x=0; x<16; ++x) {
                    surfaces[4].data[y][x]=20+y;
                    expected[1][y][x]=20+(y^field);
                }
            if (pixels_match(g,&c)) return 8;
        }
    }
    c=block(3,16,32,1);
    c.item.cbp=0; c.item.n[0]=0;
    c.head.picture=c.item.dct=1;
    background(&c,100);
    c.item.pred=GFX2_MPEG_PRED_SPLIT16X8;
    c.item.tap[0][0].parity=1;
    c.item.tap[1][0]=(GFX2_MpegTap){1,0,4,0};
    for (int y=0; y<16; ++y)
        for (int x=0; x<8; ++x) {
            surfaces[5].data[y][x]=8*y+x;
            if (!(y%2)) expected[2][y][x]=y<8 ? (y+1)*8+x : y*8+(x<7 ? x+1 : 7);
        }
    if (pixels_match(g,&c)) return 8;
    for (int fmt=3; fmt<=5; ++fmt) {
        c=block(fmt,32,32,1);
        c.item.mbx=c.item.mby=1;
        c.item.cbp=2; c.item.n[0]=0; c.item.n[4]=1;
        background(&c,100);
        int sid=fmt==4 ? 3 : 2;
        for (int y=8; y<16; ++y)
            for (int x=8; x<16; ++x) {
                int b=fmt==5 ? x*2 : x;
                surfaces[sid+3].data[y][b]=y*10+x;
                expected[sid][y][b]=y*10+x+1;
            }
        if (pixels_match(g,&c)) return 9;
    }
    return 0;
}

static struct input zero(void)
{
    struct input c=block(3,16,16,1);
    c.item.cbp=0; c.item.n[0]=0;
    return c;
}

static int prior(GX *g,enum scenario test,const char *order)
{
    struct input c=zero();
    surfaces[4].data[0][0]=17;
    scenario=test;
    events=order;
    int n=test==PENDING ? 1 : test==INVALID ? 2 : 3;
    for (int i=0; i<n; ++i) {
        GFX2_Op op={.op=GFX2_OP_FILL,.dst=4,.rop=GFX2_ROP_PATCOPY,.fg.v=93,
                    .dx=i,.dw=1,.dh=1};
        if (gx_enqueue(g,op,NULL,0)) return 1;
    }
    int rc=run(g,&c);
    if (g->queue->count) return 1;
    if (test==UNRESOLVED) return rc!=OS32_ERR_NOSYS || *events || changed();
    if (test==INVALID) {
        if (rc!=OS32_ERR_INVAL || changed() || *events!='W') return 1;
        rc=run(g,&c);
    }
    background(&c,100);
    expected[1][0][0]=93;
    return rc!=1 || *events || changed();
}

static int ownership(GX *g)
{
    // Batch, Wait, Check (gfx2_check_actual), Single submit or Application fallback,
    // Tail, Final wait, Destination and Reference locks.
    if (prior(g,PENDING,"TFDDDRRR")) return 11;
    if (prior(g,SINGLE,"BWCSTFDDDRRR") || prior(g,SOFTWARE,"BWCATFDDDRRR")) return 12;
    if (prior(g,UNRESOLVED,"BWCA")) return 13;
    if (prior(g,INVALID,"BWDDDRRR")) return 14;
    scenario=NORMAL;
    events="DDDRRR";
    struct input c=block(3,16,32,1);
    c.item.cbp=0; c.item.n[0]=0;
    c.head.picture=2;
    c.item.dct=1;
    c.item.pred=GFX2_MPEG_PRED_DUAL_PRIME;
    c.head.src[1]=c.head.dst;
    c.item.tap[0][0].parity=1;
    c.item.tap[0][1].ref=2;
    background(&c,133);
    for (int j=0; j<16; ++j) {
        for (int x=0; x<16; ++x)
            expected[1][2*j][x]=surfaces[1].data[2*j][x]=60+2*j;
        for (int x=0; x<16; ++x) expected[1][2*j+1][x]=80+j;
    }
    if (run(g,&c)!=1 || *events || changed()) return 15;

    events=NULL;
    c=zero();
    void *va;
    u32 pitch;
    if (lock(4,GFX2_LOCK_READONLY,&va,&pitch)) return 16;
    events="DDDR";
    if (run(g,&c)!=OS32_ERR_BUSY || *events || depth!=1) return 16;
    events=NULL;
    if (lock(1,0,&va,&pitch) || unlock(1) || unlock(4) || changed()) return 16;
    return 0;
}

#include "os32_gfx2_3d.h"
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#undef snprintf
static void print(const char *s);
#include "userland/system/gfxdiag_mpeg.h"

/* The fixture already supplies an INDEX8 screen. */
int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out)
{
    return OS32_ERR_NOSYS;
}

static int fault, item, top, readback, blit, presented, keys, closed, lines, calls, allocs;

void *__real_calloc(size_t, size_t);
void *__wrap_calloc(size_t n, size_t size)
{
    if (++allocs == fault && fault <= 2) return NULL;
    return __real_calloc(n,size);
}
int __real_gfx2_mpeg_items(GX *,const GFX2_MpegHead *,const GFX2_MpegItem *,u32,const u32 *);
int __wrap_gfx2_mpeg_items(GX *g,const GFX2_MpegHead *h,const GFX2_MpegItem *b,u32 n,const u32 *level)
{
    ++calls;
    return __real_gfx2_mpeg_items(g,h,b,n,level);
}

static int palette(u32 a,u32 start,u32 n,u32 *rgb) { return 0; }
int __real_gfx2_draw_close(GX *);
int __wrap_gfx2_draw_close(GX *g)
{
    if (fault==1 || fault==2) bad=1;
    return __real_gfx2_draw_close(g);
}
static int count(void) { return 1; }
static int info(u32 a,GFX2_AdapterInfo *out) { out->flags=GFX2_AF_ACTIVE; return 0; }
static int create(u32 a,u16 w,u16 h,u8 fmt,u8 pool,u8 use,u32 *sid)
{
    if (use==GFX2_USE_TEXTURE) {
        if (scratch>=3 || pool!=GFX2_POOL_VRAM) return OS32_ERR_INVAL;
        *sid=11+scratch++;
        ++created;
        surfaces[*sid].d=(GFX2_SurfaceDesc){.sid=*sid,.gen=9,.w=w,.h=h,.fmt=fmt,
            .pitch=PITCH,.bytes=PITCH*h,.pool=pool};
        return 0;
    }
    if (item==HALF_PEL && fault==3 && top==7) return OS32_ERR_NOSPC;
    if (top>=10) return OS32_ERR_NOSPC;
    *sid=++top;
    surfaces[top].d=(GFX2_SurfaceDesc){.sid=top,.gen=9,.w=w,.h=h,.fmt=fmt,
        .pitch=PITCH,.bytes=PITCH*h,.pool=pool};
    return 0;
}
static int diag_lock(u32 sid,u32 flags,void **va,u32 *pitch)
{
    if (sid>=11 && (flags!=GFX2_LOCK_DISCARD || sid!=11+depth)) bad=1;
    if (item==HALF_PEL && fault==4 && sid==8 && !flags) return OS32_ERR_NOSPC;
    if (sid>=2 && sid<=(item>=MPEG_COUNT ? 5 : 4) && flags==GFX2_LOCK_READONLY) {
        int bit=1<<(sid-2);
        if (readback & bit) bad=1;
        readback|=bit;
    }
    return lock(sid,flags,va,pitch);
}
static int release(u32 a,u32 ag,u32 sid,u32 sg,u32 *gone)
{
    if (sid>=11) {
        if (depth || sid!=10+scratch || sg!=9) bad=1;
        --scratch;
        *gone=1;
        return 0;
    }
    if (depth || sid!=top || (item==WIDE32 && !presented)) bad=1;
    *gone=1;
    if (--top==1) {
        int failed=item==HALF_PEL && fault>=3;
        int expected=item>=MPEG_COUNT ? 15 : failed ? 0 : item==YUV422 ? 1 : item==CB_NV12 ? 3 : 7;
        int pair=item==MPEG_COUNT+NV_DUAL_BOTTOM || item==MPEG_COUNT+NV_SECOND;
        if (readback!=expected || calls!=(pair ? 4 : item>=MPEG_COUNT ? 2 : failed ? 0 : 1)) bad=1;
        if (pair) {
            for (int sid=2; sid<=5; ++sid)
                for (int y=0; y<(sid&1 ? 32 : 64); y+=2)
                    for (int x=0; x<32; ++x) {
                        int mb=2*(y/(sid&1 ? 16 : 32))+x/16;
                        int block=sid&1 ? 4+x%2 : 2*(y%32/16)+x%16/8;
                        if (surfaces[sid].data[y][x]!=64+24*mb+4*block) bad=1;
                    }
        }
        ++item;
        shader=item>=MPEG_COUNT;
        readback=calls=0;
    }
    return 0;
}
/* DVD_SHADER_DESIGN §2. i386 の LE の面だけから診断の描き先を復元する。 */
static int picture(const GFX2_ExtList *list)
{
    const GFX2_MpegPicture *m=(const void *)(list+1);
    if (depth || list->h.bytes!=sizeof(*list)+sizeof(*m) || m->h.bytes!=sizeof(*m) ||
        m->map.sid!=11 || m->res_y.sid!=12 || m->res_c.sid!=13 || m->refs>2)
        return OS32_ERR_INVAL;
    if (list->check) {
        ++checks;
        return fault ? GFX2_HOW_NOSUPPORT : GFX2_HOW_HW;
    }
    for (int c=0; c<2; ++c) {
        int step=1<<c, height=64>>c;
        for (int y=0; y<height; ++y) {
            int p=y&1;
            if (m->picture && m->picture!=p+1u) continue;
            for (int x=0; x<32; ++x) {
                int sum=0, residual=0;
                for (int s=0; s<2; ++s) {
                    int row=(8*c+4*p+2*s)*4+y/(16>>c);
                    u32 a,b;
                    memcpy(&a,&surfaces[11].data[row][4*(x/16)],4);
                    memcpy(&b,&surfaces[11].data[row+4][4*(x/16)],4);
                    if (!s && (b>>24)) {
                        u16 r;
                        memcpy(&r,&surfaces[12+c].data[y][2*x],2);
                        residual=(int)r-256;
                    }
                    int wt=(b>>16)&255;
                    if (!wt) {
                        if (a!=((4097u-p)<<16 | 4096u) || (b&0xffffff)) bad=1;
                        continue;
                    }
                    int i=x+step*((int)(a&65535)-4096);
                    int j=y-p+(int)(a>>16)-4096;
                    int dx=step*(b&255), dy=(b>>8)&255;
                    if (s>=m->refs || i<0 || i+dx>=32 || j<0 || j+dy>=height)
                        return OS32_ERR_INVAL;
                    u8 (*src)[PITCH]=surfaces[m->src[s].p[c].sid].data;
                    sum+=wt*((src[j][i]+src[j][i+dx]+src[j+dy][i]+src[j+dy][i+dx]+2)/4);
                }
                int v=(sum+1)/2+residual;
                surfaces[m->dst.p[c].sid].data[y][x]=v<0 ? 0 : v>255 ? 255 : v;
            }
        }
    }
    return 0;
}

static int extended(u32 a,u32 ag,const GFX2_ExtHeader *cmd)
{
    if (cmd->code==43) {
        const GFX2_ExtList *list=(const void *)cmd;
        if (((const GFX2_ExtHeader *)(list+1))->code==GFX2_EXT_MPEG_PICTURE)
            return picture(list);
        return OS32_ERR_NOSYS;
    }
    const GFX2_VideoBlit *b=(const void *)cmd;
    if (depth || item!=WIDE32 || b->src.w!=17 || b->src.h!=16 || b->f.w!=32 ||
        b->op!=GFX2_VIDEO_OP_CONVERT || b->target.x!=8 || b->target.y!=8 ||
        b->target.w!=17 || b->target.h!=16 || b->check || b->filter || b->correct) bad=1;
    ++blit;
    return 0;
}
static int present(u32 a,u32 h,i16 x,i16 y,u16 w,u16 height)
{
    if (blit!=1 || top!=7 || depth || x!=8 || y!=8 || w!=17 || height!=16) bad=1;
    ++presented;
    return 0;
}
static u32 diag_tick(void) { return 0; }

static int key(void) { if (closed || !presented) bad=1; return ++keys; }
static int leave(u32 a) { ++closed; return 0; }

/* Only %s and two-digit %d (including -4) occur in these runs. */
int snprintf(char *out,size_t size,const char *fmt,...)
{
    va_list ap;
    va_start(ap,fmt);
    char *p=out;
    while (*fmt) {
        if (*fmt!='%') *p++=*fmt++;
        else if (*++fmt=='s') {
            const char *s=va_arg(ap,const char *);
            while (*s) *p++=*s++;
            ++fmt;
        } else {
            int v=va_arg(ap,int);
            if (v<0) { *p++='-'; v=-v; }
            if (v>=10) *p++='0'+v/10;
            *p++='0'+v%10;
            ++fmt;
        }
    }
    va_end(ap);
    *p=0;
    return p-out;
}
static void print(const char *s)
{
    static const char *names[]={"level-dc","dequant-inter","dequant-even","signed-ac",
        "half-pel","field-split","dual-prime","cb-i420","cb-yv12","cb-nv12","yuv422","empty","wide32",
        "intra","intra-field","half","b","field-dct","field","16x8","dual","dual-top","dual-bottom","second"};
    char pass[80];
    const char *want;
    if (fault==1 || fault==2) want="mpegdiag: FAIL gfx2_draw_enter rc=-4\n";
    else {
        if (closed!=1) bad=1;
        if (lines>=24) want=fault ? "mpegdiag: pixels FAIL 12/24 skip=11\n" : "mpegdiag: pixels PASS 24/24 skip=0\n";
        else if (lines>=13) {
            snprintf(pass,sizeof(pass),fault ? "mpeg nv12-%s: SKIP mpeg=sw diff=0\n" : "mpeg nv12-%s: PASS mpeg=hw diff=0\n",names[lines]);
            want=pass;
        }
        else if (fault && lines==4) want="mpeg half-pel: FAIL rc=-4 at=0  ";
        else {
            snprintf(pass,sizeof(pass),"mpeg %s: PASS%s%s",names[lines],
                     lines==YUV422 || lines==EMPTY ? "" : " mpeg=sw", lines%2 || lines==12 ? "\n" : "  ");
            want=pass;
        }
    }
    while (*s && *s==*want) { ++s; ++want; }
    if (*s || *want) bad=1;
    ++lines;
}

static int diagnostic(void)
{
    diagnosing=1;
    scenario=NORMAL;
    events=NULL;
    surfaces[1].d=(GFX2_SurfaceDesc){.sid=1,.gen=9,.w=640,.h=480,.fmt=GFX2_FMT_INDEX8};
    api.gfx2_palette_get=palette;
    api.gfx2_adapter_count=count;
    api.gfx2_adapter_info=info;
    api.gfx2_display_enter=enter;
    api.gfx2_display_leave=leave;
    api.gfx2_caps=caps;
    api.gfx2_head_info=head;
    api.gfx2_session_info=session;
    api.gfx2_screen_surface=screen;
    api.gfx2_surface_create=create;
    api.gfx2_surface_free_ref=release;
    api.gfx2_lock=diag_lock;
    api.gfx2_extended=extended;
    api.gfx2_present_draw=present;
    api.get_tick=diag_tick;
    api.kbd_trygetkey=key;
    for (fault=0; fault<=4; ++fault) {
        item=readback=blit=presented=keys=closed=lines=calls=allocs=0;
        if (fault==3) ++generation;
        checks=created=0;
        shader=0;
        top=1;
        submits=0;
        int early=fault==1 || fault==2;
        if (mpegdiag(60,3)!=!!fault || bad || depth || top!=1 || keys!=!fault ||
            closed!=!early || lines!=(early ? 1 : 25) || item!=(early ? 0 : 24) ||
            checks!=(fault==0 || fault==3 ? 3 : 0) ||
            created!=(fault==0 ? 3 : fault==3 ? 9 : 0) || scratch!=(fault<3 ? 3 : 0) ||
            presented!=!early || submits!=!early) return 17+fault;
    }
    return 0;
}

static u32 run_sid=7, run_submits;

static int free_run(u32 a,u32 ag,u32 sid,u32 sg,u32 *gone)
{
    if (sid<7 || sid>8 || surfaces[sid].locked) bad=1;
    *gone=1;
    return 0;
}

static int create_run(u32 a,const GFX2_SurfaceSpec *spec,u32 *sid,GFX2_SurfaceLayout *layout)
{
    *sid=run_sid++;
    surfaces[*sid].d.bytes=spec->bytes;
    return 0;
}

static int lock_run(u32 sid,u32 flags,void **va,u32 *pitch)
{
    static u32 buffer[2][1024*1024/4];
    if (sid<=3) return lock(sid,flags,va,pitch);
    if (flags || sid<7 || sid>8 || surfaces[sid].d.bytes!=sizeof(buffer[0])) return OS32_ERR_INVAL;
    int rc=lock(sid,flags,va,pitch);
    if (!rc) *va=buffer[sid-7];
    return rc;
}

static int submit_run(u32 a,u32 ag,const GFX2_ExtHeader *cmd)
{
    const GFX2_ExtList *list=(const void *)cmd;
    observe(list->check ? 'C' : 'S');
    if (list->check) return ag==generation ? GFX2_HOW_HW : GFX2_HOW_NOSUPPORT;
    return ++run_submits==2 ? OS32_ERR_NOSYS : 0;
}

static int run_cache(GX *g)
{
    struct input c=block(5,16,16,0);
    api.gfx2_surface_create_ex=create_run;
    api.gfx2_surface_free_ref=free_run;
    api.gfx2_lock=lock_run;
    api.gfx2_extended=submit_run;
    run_submits=0;
    g->ag=generation;
    events="CRS" "RS" "CRS" "C"; /* check, lock, submit */
    const int expected_rc[]={0, OS32_ERR_NOSYS, 0, OS32_ERR_NOSYS};
    for (int i=0; i<4; ++i) {
        if (i==3) ++g->ag;
        int rc=mpeg_run(g,&c.head,&c.item,1,c.level);
        if (rc!=expected_rc[i]) return 17;
    }
    if (bad || *events || depth) return 17;
    gfx2_mpeg_end();
    run_sid=7;
    run_submits=0;
    g->ag=generation;
    gfx2_mpeg_route(0);
    events="DD";
    c.level[0]=GFX2_MPEG_WORD(0,1022);
    if (run(g,&c)!=GFX2_HOW_SW || *events) return 18;
    for (int i=1; i<=2; ++i)
        memcpy(expected[i],surfaces[i].data,sizeof(expected[i]));
    for (int i=1; i<=2; ++i) memset(surfaces[i].data,GUARD,sizeof(expected[i]));
    gfx2_mpeg_route(1);
    events="RCS" "RSRDD";
    for (int i=0; i<2; ++i) {
        GFX2_MpegItem *mb=gfx2_mpeg_begin(g,1,64);
        if (!mb) return 18;
        *mb=c.item;
        gfx2_mpeg_add(&c.head,mb,1,c.level);
        c.head.flags|=GFX2_MPEG_HEAD_LENT;
        if (gfx2_mpeg_items(g,&c.head,mb,1,NULL)!=(i ? GFX2_HOW_SW : GFX2_HOW_HW)) return 18;
    }
    gfx2_mpeg_end();
    return *events || changed() ? 18 : 0;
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
    if (!rc) rc=diagnostic();
    if (!rc) rc=run_cache(&g);
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
