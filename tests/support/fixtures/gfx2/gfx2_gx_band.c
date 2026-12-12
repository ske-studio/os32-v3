/* Service model: hide the aliased surfaces from GX, use real HAL submit
 * for endpoint transfers and for the visible reference run. */
#include "gx_provider.h"

static int steps, waits;
#define gfx2_px_step(l,x,y) (++steps, gfx2_px_step(l,x,y))
#include "userland/lib/gfx/v2/band.c"
#undef gfx2_px_step

static u32 arena[256*1024], used;
static int deny;
void *malloc(size_t n)
{
    u32 words=(n+3)/4;
    if (deny || words>sizeof(arena)/sizeof(*arena)-used) return NULL;
    used+=words;
    return arena+used-words;
}
void *calloc(size_t n,size_t size) { return malloc(n*size); }
void free(void *p) {}

enum { W=1031, H=8, P=W*4, WIDTH=4098 };
static u8 rows[H+1][P], wide[WIDTH*4], indices[W];
static u8 result[H*P], expected[H*P];
static u32 low, high, large, indexed, current, colors[256];
static GX *g, *borrower;
static GXSurface *screen, *other, *longrow, *source;
static int hidden, probes, reject, sysmem, released, bad, reads, writes, checks, fault;
static int identity(u32 *app,u32 *ledger,u32 *gen) { *app=1; *ledger=2; *gen=3; return 0; }
static int enter(u32 mode,u32 *a,u32 *ag) { *a=device->index; *ag=device->gen; return 0; }
static int session(u32 a,GFX2_SessionInfo *s)
{
    *s=(GFX2_SessionInfo){.adapter_gen=device->gen,.transfer_fmt=GFX2_FMT_XRGB8888};
    return 0;
}
static int caps(u32 a,GFX2_Caps *c,u32 n) { *c=(GFX2_Caps){.heads=1}; return 0; }
static int head(u32 a,u32 h,GFX2_HeadInfo *i) { *i=(GFX2_HeadInfo){.attached=1}; return 0; }
static int draw(u32 a,u32 h,u32 role,u32 *sid) { *sid=low; return 0; }
static int palette(u32 a,u32 first,u32 n,u32 *rgb)
{
    if (!n) return 256;
    memcpy(rgb,colors,sizeof(colors));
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
    if (!rc) out->pool=sysmem ? GFX2_POOL_SYSMEM : GFX2_POOL_VRAM;
    return rc;
}

static int actual(u32 a,u32 ag,const GFX2_Op *o,u32 *how)
{
    int put=o->op==GFX2_OP_HOSTDATA, get=o->op==GFX2_OP_READBACK;
    if (reject) {
        int width=probes<2 ? 1 : 2048;
        if (put!=(probes%2==0) || (!put && !get) || (put?o->dw:o->sw)!=width ||
            o->pitch!=width*4) bad=1;
        *how=++probes==reject ? 0 : GFX2_HOW_SW;
        return 0;
    }
    *how=put || get ? GFX2_HOW_SW : 0;
    if (put || get) {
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
            return gfx2_submit(a,ops,n,ag,done,f);
        }
        return 0;
    }
    return gfx2_submit(a,ops,n,ag,done,f);
}
static int wait_edge(u32 a,u32 f,u32 timeout)
{
    if (f!=7+waits || writes!=1+1024*waits) bad=1;
    ++waits;
    return 0;
}
static KernelAPI api={
    .gfx2_fence_wait=wait_edge,
    .caller_identity=identity,.gfx2_display_enter=enter,.gfx2_session_info=session,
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

int probe(void)
{
    if (start_provider()) return 1;
    low=alias(rows[0],W,H,GFX2_FMT_XRGB8888,P,GFX2_ROLE_DISPLAY);
    high=alias(rows[1],W,H,GFX2_FMT_XRGB8888,P,GFX2_ROLE_CLIENT);
    large=alias(wide,WIDTH,1,GFX2_FMT_XRGB8888,sizeof(wide),GFX2_ROLE_CLIENT);
    indexed=alias(indices,W,1,GFX2_FMT_INDEX8,W,GFX2_ROLE_CLIENT);
    for (u32 i=0; i<256; ++i) colors[i]=0x010101u*(255-i);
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
    current=98;
    steps=0;
    if (gfx2_draw_create(g,2048,2048,GFX2_FMT_XRGB8888,GX_USAGE_CPU,&big) ||
        gfx2_draw_line(big,0,0,2048,2048,key) || gfx2_draw_flush(g) ||
        steps!=2048 || writes!=2048) return 15;
    if (waits!=2 || bad) return 16;
    return 0;
}
