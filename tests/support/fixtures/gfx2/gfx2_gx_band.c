/* Service model: hide the aliased surfaces from GX, use real HAL submit
 * for endpoint transfers and for the visible reference run. */
#include "gx_provider.h"

static int steps, waits, prior, batch, sends;
#define gfx2_px_step(l,x,y) (++steps, gfx2_px_step(l,x,y))
#include "userland/lib/gfx/v2/band.c"
#undef gfx2_px_step

static u32 arena[512*1024], used;
static int deny, attempts, trace, guards, fallbacks;
int __real_gx_ext_fallback(GX *, const GFX2_ExtHeader *);
int __wrap_gx_ext_fallback(GX *gx,const GFX2_ExtHeader *cmd)
{
    ++fallbacks;
    return __real_gx_ext_fallback(gx,cmd);
}

static u32 *guard[8];
void *malloc(size_t n)
{
    u32 words=(n+3)/4;
    if (++attempts==deny || words>sizeof(arena)/sizeof(*arena)-used) return NULL;
    u32 *ptr=arena+used;
    used+=words;
    if (trace) {
        if (used==sizeof(arena)/sizeof(*arena) || guards==8) return NULL;
        guard[guards++]=arena+used;
        arena[used++]=0xdeadbeef;
    }
    return ptr;
}
void *calloc(size_t n,size_t size) { return malloc(n*size); }
void free(void *p) {}

enum { W=1031, H=8, P=W*4, WIDTH=4098 };
static u8 rows[H+1][P], wide[WIDTH*4], indices[4096];
static u8 result[H*P], expected[H*P];
static u32 low, high, large, indexed, current, colors[256];
static GX *g, *borrower;
static GXSurface *screen, *other, *longrow, *source;
static int hidden, probes, reject, sysmem, released, bad, reads, writes, checks, fault;
static u32 draw_fmt=GFX2_FMT_XRGB8888;
static int no_config(const char *key, char *out, u32 cap) { return 0; }
static int identity(u32 *app,u32 *ledger,u32 *gen) { *app=1; *ledger=2; *gen=3; return 0; }
static int enter(u32 mode,u32 *a,u32 *ag) { *a=device->index; *ag=device->gen; return 0; }
static int session(u32 a,GFX2_SessionInfo *s)
{
    *s=(GFX2_SessionInfo){.adapter_gen=device->gen,.transfer_fmt=draw_fmt==GFX2_FMT_PLANAR4?GFX2_FMT_INDEX8:draw_fmt};
    return 0;
}
static int caps(u32 a,GFX2_Caps *c,u32 n) { *c=(GFX2_Caps){.heads=1}; return 0; }
static int head(u32 a,u32 h,GFX2_HeadInfo *i) { *i=(GFX2_HeadInfo){.attached=1}; return 0; }
static int draw(u32 a,u32 h,u32 role,u32 *sid) { *sid=low; return 0; }
static int palette(u32 a,u32 first,u32 n,u32 *rgb)
{
    if (!n) return draw_fmt==GFX2_FMT_PLANAR4?16:256;
    memcpy(rgb,colors,n*sizeof(*rgb));
    return 0;
}
static int create(u32 a,u16 w,u16 h,u8 fmt,u8 pool,u8 usage,u32 *sid)
{
    if (pool==GFX2_POOL_SYSMEM) ++sysmem;
    *sid=current;
    return 0;
}
static int release(u32 sid) { ++released; return 0; }
static int desc(u32 sid,GFX2_SurfaceDesc *out)
{
    if (sid==98) {
        *out=(GFX2_SurfaceDesc){.sid=sid,.w=2048,.h=2048,.fmt=GFX2_FMT_XRGB8888};
        return 0;
    }
    if (sid==99) {
        *out=(GFX2_SurfaceDesc){.sid=sid,.w=40000,.h=1,.fmt=GFX2_FMT_XRGB8888};
        return 0;
    }
    int rc=gfx2_surface_desc(sid,out);
    if (!rc && sid==low) out->fmt=draw_fmt;
    if (!rc) out->pool=sysmem ? GFX2_POOL_SYSMEM : GFX2_POOL_VRAM;
    return rc;
}

int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    __builtin_trap();
}

int copy_caller_bytes(const struct caller_access *c,const void *p,void *d,u32 bytes)
{
    memcpy(d,p,bytes);
    return 1;
}

static int extensions;
static int extension(u32 a,u32 gen,const GFX2_ExtHeader *h)
{
    ++extensions;
    return hidden ? OS32_ERR_NOSYS : gfx2_extended(a,gen,h);
}

static GFX2_Op asked[16], issued[32];
static int queries, edges;
static u32 pending, serial=100;
static int sample_x, sample_w, sampled;

static int actual(u32 a,u32 ag,const GFX2_Op *o,u32 *how)
{
    int put=o->op==GFX2_OP_HOSTDATA, get=o->op==GFX2_OP_READBACK;
    if (prior || (put && (o->dx<0 || o->dy<0)) || (get && (o->sx<0 || o->sy<0))) bad=1;
    if (get && sample_w) {
        if (reads || writes || o->src!=large || o->sx!=sample_x || o->sw!=sample_w ||
            o->sy || o->sh!=1) return OS32_ERR_INVAL;
        ++sampled;
    }
    if (reject) {
        int width=probes<2 ? 1 : 2048;
        if (put!=(probes%2==0) || (!put && !get) || (put?o->dw:o->sw)!=width ||
            o->pitch!=width*4) bad=1;
        *how=++probes==reject ? 0 : GFX2_HOW_SW;
        return 0;
    }
    *how=put || get ? GFX2_HOW_SW : 0;
    if (put || get) {
        if (trace) {
            if (edges || queries==16) bad=1;
            else asked[queries++]=*o;
        }
        ++checks;
        if (writes || o->pitch*(put?o->dh:o->sh)>8192) bad=1;
        if (fault==2 && put && o->dw==2047) *how=0;
        if (fault==1 && put) return OS32_ERR_BUSY;
    }
    return 0;
}

static int send(u32 a,const GFX2_Op *ops,u32 n,u32 ag,u32 *done,u32 *f)
{
    *done=*f=0;
    ++sends;
    if (batch) {
        if (n!=3 || ops[0].op!=GFX2_OP_FILL || ops[1].op!=GFX2_OP_COPY ||
            ops[1].sx!=32767 || ops[1].sw!=W || !(ops[1].flags&GFX2_F_SRCKEY) ||
            ops[1].skey.v!=0xff727272 || ops[1].skey.x!=ops[1].skey.v ||
            ops[2].op!=GFX2_OP_HOSTDATA || ops[2].pitch!=P || *(u8 *)ops[2].data!=0x57) bad=1;
        for (u32 i=0; i<n; ++i)
            if (ops[i].dx || ops[i].dy || ops[i].dw!=W || ops[i].dh!=1) bad=1;
        *done=n;
        return 0;
    }
    if (prior) {
        if (prior!=1 || n!=1 || ops->op!=GFX2_OP_FILL) return bad=1;
        prior=2;
        *f=42;
    }
    if (hidden) {
        for (u32 i=0; i<n; ++i) {
            const GFX2_Op *o=ops+i;
            if (o->op==GFX2_OP_FILL) {
                if (submit((GFX2_Op *)o,1)) return OS32_ERR_IO;
                ++*done;
                continue;
            }
            if (o->op==GFX2_OP_READBACK) ++reads;
            else if (o->op==GFX2_OP_HOSTDATA) ++writes;
            else return OS32_ERR_NOSYS;
            if (n!=1 || o->pitch*(o->src?o->sh:o->dh)>8192 || o->dst==99) return bad=1;
            if (o->dst==98) {
                if (o->dw!=1 || o->dh!=1 || o->dx!=writes-1 || o->dy!=writes-1) bad=1;
                *f=writes<=1024 ? 7 : 8;
                *done=1;
                return 0;
            }
            int rc=gfx2_submit(a,ops,n,ag,done,f);
            if (trace) {
                if (pending || edges==32) bad=1;
                else issued[edges++]=*o;
                *f=pending=++serial;
            }
            return rc;
        }
        return 0;
    }
    return gfx2_submit(a,ops,n,ag,done,f);
}
static int wait_edge(u32 a,u32 f,u32 timeout)
{
    if (trace) {
        if (!pending || f!=pending) bad=1;
        pending=0;
        return 0;
    }
    if (prior==2 && f==42) { prior=0; return 0; }
    if (f!=7+waits || writes!=1+1024*waits) bad=1;
    ++waits;
    return 0;
}
static KernelAPI api={
    .gfx2_fence_wait=wait_edge,.gfx2_extended=extension,
    .caller_identity=identity,.bootcfg_get=no_config, .gfx2_display_enter=enter,.gfx2_session_info=session,
    .gfx2_caps=caps,.gfx2_head_info=head,.gfx2_screen_surface=draw,.gfx2_surface_desc=desc,
    .gfx2_surface_create=create,.gfx2_surface_free=release,.gfx2_palette_get=palette,
    .gfx2_submit=send,.gfx2_check_actual=actual
};
KernelAPI *kapi=&api;

static int reuse(void)
{
    current=large;
    for (reject=1; reject<=5; ++reject) {
        probes=sysmem=released=0;
        if (gfx2_draw_create(g,WIDTH,1,GFX2_FMT_XRGB8888,GX_USAGE_REUSE,&longrow) ||
            bad || probes!=(reject<5?reject:4) || sysmem!=(reject<5) || released!=sysmem) return 2;
        if (reject<5 && gfx2_draw_free(longrow)) return 2;
    }
    reject=0;
    return 0;
}

static int compare(int test, int reverse)
{
    GXSurface *src=reverse?other:screen, *dst=reverse?screen:other;
    GXRect area={0,0,W,H}, half={0,0,W-1,H/2};
    GXColor ink={GX_COLOR_ARGB,0xff727272}, key={GX_COLOR_INDEX,3};
    if (test==8 || test==13) { dst=longrow; area=(GXRect){0,0,WIDTH,1}; }
    for (hidden=0; hidden<=1; ++hidden) {
        reads=writes=checks=0;
        for (u32 i=0; i<sizeof(rows); ++i) ((u8 *)rows)[i]=(i*37+i/P)&255;
        for (u32 i=0; i<WIDTH; ++i) gfx2_px_write(wide+i*4,GFX2_FMT_XRGB8888,0xff000000+i);
        int rc=0;
        switch (test) {
        case 3: rc=gfx2_draw_copy(dst,(GXRect){0,0,W,1},source,(GXRect){0,0,W,1},&key); break;
        case 4: rc=gfx2_draw_stretch(dst,(GXRect){-3,-1,W+3,H+1},src,half,1); break;
        case 5: rc=gfx2_draw_alpha(dst,area,src,half,119); break;
        case 6: rc=gfx2_draw_line(dst,-30,-2,W,7,ink); break;
        case 7:
            rc=gfx2_draw_fill(src,(GXRect){0,0,W,1},ink);
            if (!rc) rc=gfx2_draw_copy(dst,area,src,area,NULL);
            break;
        case 8:
        case 13:
            ink.value=0xff000003;
            rc=gfx2_draw_copy(dst,(GXRect){1,0,WIDTH-1,1},dst,(GXRect){0,0,WIDTH-1,1},test==8?NULL:&ink);
            break;
        case 11: {
            u8 bits[]={0xa5,0x4c};
            rc=gfx2_draw_mono(dst,(GXRect){-2,1,16,1},bits,2,ink,NULL);
            bits[0]=bits[1]=0;
            break;
        }
        }
        if (rc || gfx2_draw_flush(g) || bad) return test;
        if (hidden && (!writes || !checks || (test==3 && (writes!=2 || reads!=1 || checks!=3)) ||
            (test==7 && (reads!=8 || writes!=8 || checks!=2)) ||
            (test==8 && (writes!=3 || reads!=3 || checks!=4)))) return test;
        if (gfx2_draw_get(dst,area,hidden?result:expected,area.w*4)) return test;
        if (hidden) for (int i=0; i<area.w*area.h*4; ++i)
            if (result[i]!=expected[i]) return test;
    }
    return 0;
}

static int same_shape(const GFX2_Op *a,const GFX2_Op *b)
{
    return a->op==b->op && a->src==b->src && a->dst==b->dst &&
           a->sw==b->sw && a->sh==b->sh && a->dw==b->dw && a->dh==b->dh && a->pitch==b->pitch;
}

/* Reconstruct the sample interval independently from the destination PUTs. */
static int scaled(int sw,int dw,int filter,int alpha,GXSurface *dst)
{
    GXRect sr={0,0,sw,1}, dr={0,0,dw,1};
    int cpp=dst==source?1:4;
    for (hidden=0; hidden<=1; ++hidden) {
        for (int i=0; i<WIDTH*4; ++i) wide[i]=(i*73+i/17)&255;
        memset(rows,0x51,sizeof(rows));
        memset(indices,0x68,sizeof(indices));
        writes=reads=queries=edges=guards=0;
        trace=hidden;
        int rc=alpha ? gfx2_draw_alpha(dst,dr,longrow,sr,97) :
                       gfx2_draw_stretch(dst,dr,longrow,sr,filter);
        if (rc || gfx2_draw_flush(g) || bad || pending) return 17;
        trace=0;
        if (gfx2_draw_get(dst,dr,hidden?result:expected,dw*cpp)) return 17;
    }
    for (int i=0; i<dw*cpp; ++i) if (result[i]!=expected[i]) return 17;
    for (int i=0; i<guards; ++i) if (*guard[i]!=0xdeadbeef) return 17;
    for (int i=0; i<queries; ++i) {
        if (alpha && asked[i].dst && asked[i].dw==1) continue; /* sparse PUT probe */
        int j=0;
        while (j<edges && !same_shape(asked+i,issued+j)) ++j;
        if (j==edges) return 17;
    }
    int x=0, sample=0;
    for (int i=0; i<edges; ++i) {
        GFX2_Op *o=issued+i;
        int j=0;
        while (j<queries && !same_shape(asked+j,o)) ++j;
        if (j==queries) return 17;
        if (!o->dst) continue;
        if (o->dx!=x || o->dh!=1 || o->pitch!=o->dw*cpp || sample>=edges) return 17;
        GFX2_Op *get=issued+sample++;
        int first=((2*x+1)*sw-filter*dw)/(2*dw);
        x+=o->dw;
        int end=((2*x-1)*sw-filter*dw)/(2*dw)+1+filter;
        if (end>sw) end=sw;
        if (alpha && (i==0 || issued[i-1].src!=dst->desc.sid ||
            issued[i-1].sx!=o->dx || issued[i-1].sw!=o->dw || issued[i-1].sh!=1)) return 17;
        if (get->src!=large || get->sx!=first || get->sw!=end-first ||
            get->sy || get->sh!=1 || get->pitch!=4*get->sw) return 17;
    }
    return x!=dw || sample*(2+alpha)!=edges ? 17 : 0;
}

static int extensions_test(void)
{
    GXSurface *argb, *mask;
    static u8 rgba[3][W*4+4], covers[3][W*4+4];
    current=alias(&rgba[0][0],W,3,GFX2_FMT_ARGB8888,sizeof(rgba[0]),GFX2_ROLE_CLIENT);
    if (gfx2_draw_create(g,W,3,GFX2_FMT_ARGB8888,GX_USAGE_REUSE,&argb)) return 18;
    current=alias(&covers[0][0],W,3,GFX2_FMT_ARGB8888,sizeof(covers[0]),GFX2_ROLE_CLIENT);
    if (gfx2_draw_create(g,W,3,GFX2_FMT_ARGB8888,GX_USAGE_REUSE,&mask)) return 18;
    GFX2_Composite c={.h={GFX2_EXT_COMPOSITE,sizeof(c)},.mask_kind=GFX2_MASK_COMPONENT,
                      .dx=-2,.sy=1,.mx=1,.w=W-1,.hgt=2};
    GFX2_MaskedRop m={.h={GFX2_EXT_MASKED_ROP,sizeof(m)},.planemask=0x37935ac3,
        .op={.op=GFX2_OP_FILL,.rop=0x5a,.fg.v=0xaa557733,.dw=W,.dh=2}};
    for (int test=0; test<=15; ++test) {
        int err=test<13?18:19;
        for (hidden=0; hidden<=1; ++hidden) {
            writes=reads=extensions=0;
            for (u32 i=0; i<sizeof(rgba); ++i) {
                ((u8 *)rgba)[i]=(i*71+i/23)&255;
                ((u8 *)covers)[i]=i%32<4?0:(i*39)&255;
            }
            int rc;
            if (test<13) {
                c.rule=test;
                rc=gfx2_draw_extended(borrower,argb,argb,mask,&c.h);
            } else {
                if (test==14) m.op=(GFX2_Op){.op=GFX2_OP_COPY,.rop=GFX2_ROP_SRCCOPY,
                    .sw=W,.dw=W,.sh=2,.dh=2,.sy=1,.flags=GFX2_F_DSTKEY,.dkey.x=0x7fffffff};
                if (test==15) m.op=(GFX2_Op){.op=GFX2_OP_LINE,.rop=0x5a,.fg.v=0x12345678,
                    .dx=W-1,.sy=2,.flags=GFX2_F_CLIP,.cx=3,.cw=W-6,.ch=2};
                rc=gfx2_draw_extended(g,argb,test==14?mask:NULL,NULL,&m.h);
            }
            if (rc || bad || extensions!=1 || (hidden && !!writes!=(test!=GFX2_RULE_DST))) return err;
            if (gfx2_draw_get(argb,(GXRect){0,0,W,3},hidden?result:expected,W*4)) return err;
            for (int y=0; y<3; ++y) for (int i=W*4; i<W*4+4; ++i) {
                int n=y*sizeof(rgba[0])+i;
                if (rgba[y][i]!=((n*71+n/23)&255)) return err;
            }
        }
        for (int i=0; i<W*3*4; ++i) if (result[i]!=expected[i]) return err;
    }
    /* Separate sids, same rows. PUT at y=1 overwrites the next mask row. */
    GXSurface *shared;
    reads=writes=0;
    current=alias(rgba[0],W,3,GFX2_FMT_ARGB8888,sizeof(rgba[0]),GFX2_ROLE_CLIENT);
    if (gfx2_draw_create(g,W,3,GFX2_FMT_ARGB8888,GX_USAGE_REUSE,&shared) ||
        shared->desc.sid==argb->desc.sid) return 18;
    GFX2_Composite overlap={.h={GFX2_EXT_COMPOSITE,sizeof(c)},.rule=GFX2_RULE_SRC,
        .src_kind=GFX2_SRC_SOLID,.solid=0x80808080,.mask_kind=GFX2_MASK_COMPONENT,.dy=1,.w=W,.hgt=2};
    for (hidden=0; hidden<=1; ++hidden) {
        memset(rgba[0],0,sizeof(rgba[0]));
        memset(rgba[1],0xff,sizeof(rgba[1]));
        memset(rgba[2],0x42,sizeof(rgba[2]));
        reads=writes=attempts=0;
        if (gfx2_draw_extended(g,argb,NULL,shared,&overlap.h) || bad ||
            (hidden && writes!=2) || rgba[1][0]!=0 || rgba[2][0]!=0x80) return 18;
        memcpy(hidden?result:expected,rgba,sizeof(rgba));
    }
    for (u32 i=0; i<sizeof(rgba); ++i) if (result[i]!=expected[i]) return 18;

    /* Fail each allocation of the successful T, including the mask snapshot. */
    hidden=1;
    attempts=reads=writes=0;
    if (gfx2_draw_extended(g,argb,argb,mask,&c.h) || !attempts || bad) return 20;
    int count=attempts;
    for (int nth=1; nth<=count; ++nth) {
        reads=writes=extensions=fallbacks=attempts=0;
        deny=nth;
        if (gfx2_draw_extended(g,argb,argb,mask,&c.h)!=OS32_ERR_NOSPC ||
            attempts!=nth || reads || writes || extensions!=1 || fallbacks!=1) return 20;
    }
    deny=0;
    extensions=reads=writes=0;
    fault=2;
    m.op=(GFX2_Op){.op=GFX2_OP_FILL,.dw=2047,.dh=1,.rop=GFX2_ROP_PATCOPY};
    if (gfx2_draw_extended(g,longrow,NULL,NULL,&m.h)!=OS32_ERR_NOSYS || reads || writes || extensions!=1) return 20;
    fault=0;
    return 0;
}

/* The four-plane DRAW exposes one byte per index on the transfer edge. */
static int borrowed_draw(u32 fmt,int cpp)
{
    static u8 a8[]={0,20,255,0,0,144,0,0};
    static u8 row[36];
    GXSurface *alpha;
    draw_fmt=fmt;
    u32 transfer=fmt==GFX2_FMT_PLANAR4?GFX2_FMT_INDEX8:fmt;
    low=alias(row,8,1,transfer,sizeof(row),GFX2_ROLE_DISPLAY);
    current=alias(a8,8,1,GFX2_FMT_A8,8,GFX2_ROLE_CLIENT);
    if (gfx2_draw_enter(0,&g) || gfx2_draw_borrow_display(g,&borrower) ||
        gfx2_draw_screen(borrower,&screen) ||
        gfx2_draw_create(g,8,1,GFX2_FMT_A8,GX_USAGE_CPU,&alpha)) return 18;
    GFX2_Composite over={.h={GFX2_EXT_COMPOSITE,sizeof(over)},.rule=GFX2_RULE_OVER,
        .src_kind=GFX2_SRC_SOLID,.solid=0x80402010,.mask_kind=GFX2_MASK_A8,.w=8,.hgt=1};
    if (fmt==GFX2_FMT_PLANAR4) {
        // A client INDEX8 surface can store a transparent byte outside the 16 colors.
        GXSurface *sprite;
        GXRect pair={0,0,2,1};
        GXColor key={GX_COLOR_INDEX,255}, invalid={GX_COLOR_INDEX,256};
        current=indexed;
        indices[0]=255;
        indices[1]=7;
        row[0]=row[1]=9;
        hidden=0;
        if (gfx2_draw_create(g,W,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&sprite) ||
            gfx2_draw_fill(sprite,pair,key)!=OS32_ERR_INVAL ||
            gfx2_draw_copy(screen,pair,sprite,pair,&invalid)!=OS32_ERR_INVAL ||
            gfx2_draw_copy(screen,pair,sprite,pair,&key) || gfx2_draw_flush(g) ||
            row[0]!=9 || row[1]!=7 || gfx2_draw_free(sprite)) return 34;
        over.solid=0xff000000;
        for (int i=0; i<16; ++i) colors[i]=0x111111u*(15-i);
        /* Black over white on a 16-step descending grey ramp. */
        const u8 grey[]={0,1,15,0,0,8,0,0};
        memcpy(expected,grey,sizeof(grey));
    }
    for (hidden=fmt==GFX2_FMT_PLANAR4; hidden<=1; ++hidden) {
        memset(row,0x53,sizeof(row));
        if (fmt==GFX2_FMT_PLANAR4) memset(row,0,8);
        reads=writes=extensions=edges=queries=guards=0;
        trace=hidden;
        if (gfx2_draw_extended(borrower,screen,NULL,alpha,&over.h) || extensions!=1 ||
            bad || pending) return 18;
        trace=0;
        if (hidden && (edges!=4 || reads!=2 || writes!=2 ||
            issued[0].src!=alpha->desc.sid || issued[0].sw!=8 || issued[0].pitch!=8 ||
            issued[1].src!=low || issued[1].sw!=8 || issued[1].pitch!=8*cpp ||
            issued[2].dst!=low || issued[2].dx!=1 || issued[2].dw!=2 || issued[2].pitch!=2*cpp ||
            issued[3].dst!=low || issued[3].dx!=5 || issued[3].dw!=1 || issued[3].pitch!=cpp)) return 18;
        for (int i=8*cpp; i<(int)sizeof(row); ++i) if (row[i]!=0x53) return 18;
        if (gfx2_draw_get(screen,(GXRect){0,0,8,1},hidden?result:expected,8*cpp)) return 18;
    }
    for (int i=0; i<8*cpp; ++i) if (result[i]!=expected[i]) return 18;
    return 0;
}

/* The preceding fill supplies a real background and a delayed fence.
 * Check the full visible rectangle, including untouched pixels. */
static int geometry(int test)
{
    GXColor ink={GX_COLOR_ARGB,0xff727272}, black={GX_COLOR_ARGB,0xff000000};
    GXRect area={0,0,W,H}, dst={-69900,0,70000,1}, src={0,0,WIDTH,1};
    static u8 bits[5013];
    bits[5000]=0xa1;
    for (int x=0; x<WIDTH; ++x)
        gfx2_px_write(wide+4*x,GFX2_FMT_XRGB8888,0xff000000u|(x&255));
    reads=writes=checks=0;
    prior=1;
    if (gfx2_draw_fill(screen,area,black)) return test;
    int rc;
    if (test==21) rc=gfx2_draw_stretch(screen,dst,longrow,src,0);
    else if (test==22) rc=gfx2_draw_alpha(screen,dst,longrow,src,128);
    else if (test==23) rc=gfx2_draw_line(screen,-40000,-10000,40000,10001,ink);
    else if (test==33) rc=gfx2_draw_line(screen,16-0x3fffffff,0,16,0,ink);
    else rc=gfx2_draw_mono(screen,(GXRect){test==24 ? -40000 : -40001,0,40100,1},bits,sizeof(bits),ink,NULL);
    if (rc || prior || !checks || !writes || bad) return test;
    if (gfx2_draw_get(screen,area,result,P)) return test;
    for (int y=0; y<H; ++y) for (int x=0; x<W; ++x) {
        u32 value=black.value;
        if (test<=22 && !y && x<100) {
            u32 sample=((2*(69900+x)+1)*WIDTH/140000)&255;
            value|=test==21 ? sample : (sample*128+127)/255;
        }
        if (test==23 && y==((x+40000)*20001+39999)/80000-10000) value=ink.value;
        if (test==33 && !y && x<16) value=ink.value;
        if (test==32 && !y && (x==1 || x==6)) value=ink.value;
        if (test==24 && !y && (x==0 || x==2 || x==7)) value=ink.value;
        if (gfx2_px_read(result+y*P+x*4,GFX2_FMT_XRGB8888)!=value) return test;
    }
    return 0;
}

static int clipped(GXSurface *big)
{
    static u8 data[2][200004];
    GXRect r={-40000,-1,50000,2}, empty={-60000,0,50000,1};
    GXColor ink={GX_COLOR_ARGB,0xff727272};
    reads=writes=checks=sends=0;
    if (gfx2_draw_fill(screen,empty,ink) ||
        gfx2_draw_copy(screen,(GXRect){-40000,0,W,1},other,(GXRect){0,0,W,1},NULL) ||
        gfx2_draw_put(screen,empty,data,sizeof(data[0])) ||
        gfx2_draw_fill(screen,(GXRect){0,0,1,0},ink)!=OS32_ERR_INVAL ||
        gfx2_draw_copy(screen,(GXRect){-40000,0,W,1},other,(GXRect){1,0,W,1},NULL)!=OS32_ERR_INVAL ||
        gfx2_draw_put(screen,r,data,199999)!=OS32_ERR_INVAL ||
        gfx2_draw_get(screen,(GXRect){-1,0,1,1},result,4)!=OS32_ERR_INVAL ||
        gfx2_draw_line(screen,16-0x40000000,0,16,0,ink)!=OS32_ERR_INVAL ||
        gfx2_draw_flush(g) || sends || checks) return 25;

    data[1][160000]=0x57;
    batch=1;
    if (gfx2_draw_fill(screen,r,ink) ||
        gfx2_draw_copy(screen,(GXRect){-32767,0,40000,1},big,(GXRect){0,0,40000,1},&ink) ||
        gfx2_draw_put(screen,r,data,sizeof(data[0])) || sends || checks ||
        gfx2_draw_flush(g) || sends!=1 || bad || checks) return 26;
    batch=0;
    return 0;
}

/* Python supplies dst, filter, GET bounds, 100 positions and 100 blue values. */
extern const unsigned wide_ref[4][204];

static int wide_samples(void)
{
    for (int k=0; k<4; ++k) {
        const unsigned *ref=wide_ref[k];
        int dst=ref[0], filter=ref[1];
        for (int x=0; x<100; ++x)
            if (gfx2_px_position_wide(dst-100+x,4096,dst,filter)!=ref[4+x])
                return filter ? 28 : 27;
        for (int x=0; x<4096; ++x) {
            u32 blue=k%2 ? (x%2)*255 : x&255;
            gfx2_px_write(wide+4*x,GFX2_FMT_XRGB8888,0xff000000u|blue);
        }
        GXRect visible={0,0,100,1}, dr={100-dst,0,dst,1}, sr={0,0,4096,1};
        GXColor black={GX_COLOR_ARGB,0xff000000};
        reads=writes=sampled=0;
        sample_x=ref[2];
        sample_w=ref[3];
        prior=1;
        if (gfx2_draw_fill(screen,visible,black)) return 31;
        int rc=gfx2_draw_stretch(screen,dr,longrow,sr,filter);
        if (sampled!=1) return 30;
        sample_w=0;
        if (rc || prior || bad || reads!=1 || writes!=1 ||
            gfx2_draw_get(screen,visible,result,400)) return 31;
        for (int x=0; x<100; ++x)
            if (gfx2_px_read(result+4*x,GFX2_FMT_XRGB8888)!=(0xff000000u|ref[104+x])) return 31;
    }
    return 0;
}

static int wide_edges(void)
{
    /* An interior slice needs the right neighbour even on its last pixel. */
    reads=writes=sampled=0;
    sample_x=1;
    sample_w=2;
    int rc=gfx2_draw_stretch(screen,(GXRect){-35000,0,70000,1},longrow,(GXRect){0,0,3,1},1);
    sample_w=0;
    if (rc || sampled!=1 || bad) return 30;

    const u32 dst=2147483647;
    i32 start;
    if (gfx2_px_position_wide(dst-2,3,dst,0)!=196607 ||
        gfx2_px_position_wide(dst-2,3,dst,1)!=163839 ||
        gfx2_px_position_wide(0,3,dst,1)!=0 ||
        gfx2_px_span_wide(0,1,3,dst,1,&start)!=2 || start!=0 ||
        gfx2_px_position_wide(dst-1,3,dst,1)!=163839 ||
        gfx2_px_span_wide(dst-1,1,3,dst,1,&start)!=1 || start!=2) return 29;
    return 0;
}

int probe(void)
{
    if (start_provider()) return 1;
    low=alias(rows[0],W,H,GFX2_FMT_XRGB8888,P,GFX2_ROLE_DISPLAY);
    high=alias(rows[1],W,H,GFX2_FMT_XRGB8888,P,GFX2_ROLE_CLIENT);
    large=alias(wide,WIDTH,1,GFX2_FMT_XRGB8888,sizeof(wide),GFX2_ROLE_CLIENT);
    indexed=alias(indices,W,1,GFX2_FMT_INDEX8,W,GFX2_ROLE_CLIENT);
    for (u32 i=0; i<256; ++i) colors[i]=0x010101u*(255-i);
    /* No LIB table in this comparison. Give HAL the default RGB for the
     * one opaque index so the visible run remains an independent reference. */
    colors[6]=0x777700;
    memset(indices,6,W);
    indices[4]=3;
    if (gfx2_palette(device->index,0,256,colors) || gfx2_draw_enter(0,&g) ||
        gfx2_draw_screen(g,&screen) || gfx2_draw_borrow_display(g,&borrower)) return 1;
    if (reuse()) return 2;
    current=high;
    if (gfx2_draw_create(borrower,W,H,GFX2_FMT_XRGB8888,GX_USAGE_REUSE,&other)) return 1;
    current=indexed;
    if (gfx2_draw_create(g,W,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&source)) return 1;
    for (int i=3; i<=8; ++i) if (compare(i,0)) return i;
    if (compare(7,1)) return 7;
    if (compare(11,0)) return 11;
    if (compare(13,0)) return 13;
    hidden=1;
    GXRect r={0,0,W,H};
    writes=reads=0;
    attempts=0;
    deny=1;
    if (gfx2_draw_copy(other,r,screen,r,NULL) || gfx2_draw_flush(g)!=OS32_ERR_NOSPC || writes) return 9;
    deny=0;
    fault=1;
    if (gfx2_draw_copy(other,r,screen,r,NULL) || gfx2_draw_flush(g)!=OS32_ERR_BUSY || writes || reads) return 12;
    fault=2;
    GXColor key={GX_COLOR_ARGB,0xff000003};
    if (gfx2_draw_copy(longrow,(GXRect){1,0,4095,1},longrow,(GXRect){0,0,4095,1},&key) ||
        gfx2_draw_flush(g)!=OS32_ERR_NOSYS || reads || writes || bad) return 14;
    fault=0;
    current=99;
    GXSurface *big;
    if (gfx2_draw_create(g,40000,1,GFX2_FMT_XRGB8888,GX_USAGE_CPU,&big) ||
        gfx2_draw_stretch(big,(GXRect){0,0,40000,1},screen,(GXRect){0,0,W,1},0) ||
        gfx2_draw_flush(g)!=OS32_ERR_NOSYS || reads || writes || bad) return 10;
    if (gfx2_draw_stretch(screen,(GXRect){0,0,W,1},big,(GXRect){0,0,40000,1},0) ||
        gfx2_draw_flush(g)!=OS32_ERR_NOSYS || reads || writes || bad) return 10;
    for (int i=21; i<=24; ++i) if (geometry(i)) return i;
    for (int i=32; i<=33; ++i) if (geometry(i)) return i;
    int samples_rc=wide_samples();
    if (samples_rc) return samples_rc;
    int edge_rc=wide_edges();
    if (edge_rc) return edge_rc;
    reads=writes=0;
    if (gfx2_draw_stretch(big,(GXRect){-30000,0,70000,1},screen,(GXRect){0,0,W,1},0)
        !=OS32_ERR_NOSYS || reads || writes || bad) return 10;
    int rc=clipped(big);
    if (rc) return rc;
    current=98;
    steps=0;
    if (gfx2_draw_create(g,2048,2048,GFX2_FMT_XRGB8888,GX_USAGE_CPU,&big) ||
        gfx2_draw_line(big,0,0,2048,2048,key) || gfx2_draw_flush(g) ||
        steps!=2048 || writes!=2048) return 15;
    if (waits!=2 || bad) return 16;
    reads=writes=0;
    current=alias(indices,4096,1,GFX2_FMT_INDEX8,4096,GFX2_ROLE_CLIENT);
    if (gfx2_draw_create(g,4096,1,GFX2_FMT_INDEX8,GX_USAGE_REUSE,&source)) return 17;
    for (int filter=0; filter<=1; ++filter)
        if (scaled(512,1024,filter,0,other) || scaled(4096,1024,filter,0,other)) return 17;
    if (scaled(4096,1024,0,1,other) || scaled(4096,4096,0,0,source) ||
        scaled(4096,4096,0,1,source) || scaled(4096,2459,1,0,longrow)) return 17;
    reads=writes=0;
    rc=extensions_test();
    if (rc) return rc;
    if (borrowed_draw(GFX2_FMT_XRGB8888,4) || borrowed_draw(GFX2_FMT_RGB565,2)) return 18;
    int planar=borrowed_draw(GFX2_FMT_PLANAR4,1);
    if (planar) return planar;
    return 0;
}
