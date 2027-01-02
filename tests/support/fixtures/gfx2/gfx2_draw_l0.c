/* Observe SDK calls at its resident service boundary. */
#include "../fail.h"
#include "userland/lib/gfx/v2/gx_internal.h"

#include "os32_gfx2_ext2d.h"
#include "os32_gfx2_video.h"

KernelAPI *kapi;
static u32 events, cursor_sid;
static u32 cpp, filled;
static int palette_rc;
static int set_palette(u32 a,u32 first,u32 n,const u32 *rgb) { return palette_rc; }
static const GFX2_ExtHeader *expected;
static u32 ag=7, draw=51, scan=11, next_sid=80, active_mode=3;
static int fixed_scan, lose_on_mode, gen_rc, cleanup_rc;
static int fail_session, fail_head_after_mode, fail_next_head;
static u32 selected_head, closing, frees_at_leave, frees_at_session;
static u32 mode_heads, mode_gens;
static u32 mode_screens;
static u32 head_calls, screen_calls, lost_heads, lost_screens, lost_frees;
static u32 create_calls, free_calls, mode_calls;
static u32 put_dst, get_src, presented_head;
static u32 submits, commands, leaves, releases, check_calls, wait_calls, queries, last_wait;
static u32 issued, generations, released, prior_released, last_pool;
static int reject_fill, wait_rc, leave_rc, mode_rc, create_rc;
static u32 post_wait_gen, band_sid, locks, unlocks;
static u8 band[9000];
static u8 image[9000], pixels[9000];

static int gen(u32 a,u32 *out) { generations++; if (gen_rc) return gen_rc; if (a!=5) return OS32_ERR_INVAL; *out=ag; return 0; }
static int enter(u32 mode,u32 *a,u32 *out)
{
    if (fixed_scan) active_mode=3;
    *a=5;
    return gen(*a,out);
}
static int leave(u32 a)
{
    leaves++; frees_at_leave=free_calls;
    if (!leave_rc) scan=11;
    return leave_rc;
}
static int session(u32 a,GFX2_SessionInfo *s)
{
    if (fail_session) { frees_at_session=free_calls; fail_session=0; return OS32_ERR_IO; }
    *s=(GFX2_SessionInfo){.adapter_gen=ag,.transfer_fmt=GFX2_FMT_INDEX8,.colors=16};
    return 0;
}
static int caps(u32 a,GFX2_Caps *c,u32 n) { *c=(GFX2_Caps){.heads=2}; return 0; }
static int head(u32 a,u32 h,GFX2_HeadInfo *info)
{
    head_calls++;
    if (fail_next_head) { fail_next_head=0; return OS32_ERR_IO; }
    *info=(GFX2_HeadInfo){.head=h,.attached=(h==selected_head),.connector_mask=4,.scanout_sid=scan,
                          .fmt_scanout=(1u<<GFX2_FMT_INDEX8) | (fixed_scan ? 1u<<GFX2_FMT_RGB565 : 0),.mode_id=active_mode};
    return 0;
}
static int screen(u32 a,u32 h,u32 role,u32 *out)
{
    screen_calls++;
    if (h!=selected_head || role!=GFX2_ROLE_DRAW) return OS32_ERR_INVAL;
    *out=draw;
    return 0;
}
static int describe(u32 sid,GFX2_SurfaceDesc *s)
{
    *s=(GFX2_SurfaceDesc){.sid=sid,.gen=sid,.w=9000,.h=1,.fmt=GFX2_FMT_INDEX8};
    return 0;
}
static int count(u32 a,u32 h,u32 fmt)
{
    if (h!=selected_head) return OS32_ERR_INVAL;
    if (fixed_scan) return fmt==GFX2_FMT_INDEX8 || fmt==GFX2_FMT_RGB565 ? 1 : OS32_ERR_INVAL;
    return fmt==GFX2_FMT_INDEX8 ? 2 : OS32_ERR_INVAL;
}
static int mode(u32 a,u32 h,u32 fmt,u32 i,GFX2_ModeInfo *m)
{
    if (fixed_scan && h==selected_head && !i) {
        *m=(GFX2_ModeInfo){.id=fmt==GFX2_FMT_RGB565 ? 7 : 3,.w=640,.h=480,.fmt=fmt};
        return 0;
    }
    if (i>=2 || h!=selected_head) return OS32_ERR_INVAL;
    *m=(GFX2_ModeInfo){.id=i?7:3,.w=i?640:800,.h=i?480:600,.fmt=fmt,.reserved=GFX2_POOL_SYSMEM};
    return 0;
}
static int create(u32 a,u16 w,u16 h,u8 fmt,u8 pool,u8 use,u32 *sid)
{
    create_calls++;
    last_pool=pool;
    if (create_rc) return create_rc;
    *sid=++next_sid;
    return 0;
}
static int lock(u32 sid,u32 flags,void **ptr,u32 *pitch)
{
    if (sid!=next_sid || flags!=GFX2_LOCK_DISCARD) return OS32_ERR_INVAL;
    band_sid=sid;
    locks++;
    *ptr=band; *pitch=sizeof(band);
    return 0;
}
static int unlock(u32 sid)
{
    if (sid!=band_sid) return OS32_ERR_INVAL;
    unlocks++;
    if (!cleanup_rc) band_sid=0;
    return cleanup_rc;
}
static int release(u32 sid)
{
    free_calls++;
    if (cleanup_rc) return cleanup_rc;
    if (sid==scan) { closing=sid; return 0; }
    if (sid==band_sid) return OS32_ERR_BUSY;
    releases++; prior_released=released; released=sid;
    return 0;
}
/* A mode change ends scrolling, which these probes never start. */
static int scroll_off(u32 a, u32 h, u32 sid, u32 flags, u32 timeout) { return 0; }
static int set_mode(u32 a,u32 h,u32 mask,u32 id,u32 sid)
{
    mode_calls++;
    if (h!=selected_head || mask!=4) return OS32_ERR_INVAL;
    if (fixed_scan) {
        if (sid!=scan) return OS32_ERR_NOSYS;
    } else if (sid!=next_sid || last_pool!=GFX2_POOL_SYSMEM) return OS32_ERR_INVAL;
    mode_screens=screen_calls; mode_heads=head_calls; mode_gens=generations;
    /* A rejection keeps the mode and its DRAW. */
    fail_next_head=fail_head_after_mode;
    if (lose_on_mode) {
        ag++; lost_heads=head_calls; lost_screens=screen_calls; lost_frees=free_calls;
        return OS32_ERR_IO;
    }
    if (!mode_rc) {
        if (sid!=scan || id!=active_mode) draw++;
        scan=sid; active_mode=id;
    }
    return mode_rc;
}
static int present(u32 a,u32 h,i16 x,i16 y,u16 w,u16 height)
{
    presented_head=h;
    return 0;
}
static int palette(u32 a,u32 first,u32 n,u32 *rgb)
{
    if (!n) return 16;
    if (n!=16) return OS32_ERR_INVAL;
    for (u32 i=0; i<n; i++) rgb[i]=i;
    return 0;
}
static int submit(u32 a,const GFX2_Op *ops,u32 n,u32 generation,u32 *done,u32 *f)
{
    if (a!=5 || generation!=ag) return OS32_ERR_STALE;
    events=events*10+1;
    submits++;
    *done=*f=0;
    if (reject_fill && n && ops[0].op==GFX2_OP_FILL) return OS32_ERR_NOSYS;
    for (u32 i=0; i<n; i++) {
        const GFX2_Op *op=&ops[i];
        if (op->op==GFX2_OP_FILL) filled=op->fg.v;
        if (op->op==GFX2_OP_HOSTDATA || op->op==GFX2_OP_READBACK) {
            int read=op->op==GFX2_OP_READBACK;
            if (read) get_src=op->src; else put_dst=op->dst;
            u32 x=read?op->sx:op->dx, w=read?op->sw:op->dw;
            if (cpp && (read ? op->src : op->dst)==draw) {
                x=8+x*cpp;
                w*=cpp;
            }
            if (x>sizeof(image) || w>sizeof(image)-x) return OS32_ERR_INVAL;
            u8 *p=(u8 *)op->data;
            for (u32 j=0; j<w; j++)
                if (read) p[j]=image[x+j]; else image[x+j]=p[j];
        }
        (*done)++;
        commands++;
    }
    *f=++issued;
    return 0;
}
static int actual(u32 a,u32 g,const GFX2_Op *op,u32 *how)
{
    check_calls++;
    *how=reject_fill!=1 && (op->op==GFX2_OP_HOSTDATA || op->op==GFX2_OP_READBACK) ? GFX2_HOW_SW : GFX2_HOW_NOSUPPORT;
    return 0;
}
static int wait(u32 a,u32 f,u32 dl)
{
    events=events*10+2;
    wait_calls++; last_wait=f;
    if (post_wait_gen) ag=post_wait_gen;
    return wait_rc;
}
static int query(u32 a,u32 *complete,u32 *fail)
{
    queries++; *complete=0; *fail=issued;
    return 0;
}
static int extended(u32 a,u32 generation,const GFX2_ExtHeader *cmd)
{
    events=events*10+3;
    return a==5 && generation==ag && cmd==expected ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
}

static int cursor_image(u32 a,u32 head,u32 sid)
{
    events=events*10+4;
    return a==5 && head==2 && sid==cursor_sid ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
}

static int cursor_move(u32 a,u32 head,i32 x,i32 y)
{
    events=events*10+5;
    return a==5 && head==2 && x==-8 && y==9 ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
}

static int cursor_show(u32 a,u32 head,u32 show)
{
    events=events*10+6;
    return a==5 && head==2 && show==1 ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
}

static WmGfx wm={.version=1,.size=sizeof(WmGfx),.display_enter=enter,.display_leave=leave,
    .adapter_gen=gen,.caps=caps,.session_info=session,.head_info=head,.screen_surface=screen,
    .lock=lock,.unlock=unlock,.surface_desc=describe,.surface_create=create,.surface_free=release,.mode_count=count,
    .mode_get=mode,.mode_set=set_mode,.palette=set_palette,.palette_get=palette,.submit=submit,.check_actual=actual,
    .fence_wait=wait,.fence_query=query,.extended=extended,
    .cursor_image=cursor_image,.cursor_move=cursor_move,.cursor_show=cursor_show};

static int lifetime(void)
{
    GX *g,*borrow;
    GXSurface *s,*next;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_borrow_display(g,&borrow) ||
        gfx2_draw_screen(borrow,&s) || !gfx2_draw_free(s) ||
        gfx2_draw_mode(borrow,7)!=OS32_ERR_BUSY || gfx2_draw_close(borrow) || leaves) FAIL("mode and borrowed lifetimes (borrow close)");
    create_rc=OS32_ERR_NOSPC;
    if (gfx2_draw_mode(g,7)!=create_rc || gfx2_draw_screen(g,&next) || next!=s) FAIL("mode and borrowed lifetimes (same screen)");
    create_rc=0;
    if (gfx2_draw_borrow_display(g,&borrow) || gfx2_draw_mode(g,7) || active_mode!=7 ||
        gfx2_draw_put(s,(GXRect){0,0,1,1},pixels,1)!=OS32_ERR_STALE ||
        gfx2_draw_screen(borrow,&next)!=OS32_ERR_STALE || gfx2_draw_close(borrow)) FAIL("mode and borrowed lifetimes (stale borrow)");
    GXRect one={0,0,1,1};
    u8 pixel=37;
    if (gfx2_draw_screen(g,&s) || gfx2_draw_put(s,one,&pixel,1) || gfx2_draw_flush(g) ||
        image[0]!=pixel || head_calls!=mode_heads+1 || generations!=mode_gens+1) FAIL("mode and borrowed lifetimes (mode generation)");
    mode_rc=OS32_ERR_BUSY;
    u32 calls=screen_calls, old_draw=draw;
    put_dst=get_src=0;
    if (gfx2_draw_mode(g,3)!=mode_rc || released!=next_sid || releases!=1 ||
        active_mode!=7 || screen_calls!=calls || screen_calls!=mode_screens ||
        head_calls!=mode_heads+1 || generations!=mode_gens+1 ||
        gfx2_draw_screen(g,&next) || next!=s || gfx2_draw_get(s,one,&pixel,1) || pixel!=37 ||
        get_src!=old_draw || gfx2_draw_put(s,one,&pixel,1) || gfx2_draw_flush(g) ||
        put_dst!=old_draw) FAIL("mode and borrowed lifetimes");
    mode_rc=0;
    if (gfx2_draw_borrow_display(g,&borrow)) FAIL("mode and borrowed lifetimes (borrow again)");
    u32 before=free_calls;
    leave_rc=OS32_ERR_IO;
    if (gfx2_draw_close(g)!=OS32_ERR_IO || leaves!=1 || frees_at_leave!=before ||
        free_calls!=before+1 || closing!=scan || releases!=1 ||
        gfx2_draw_flush(borrow)!=OS32_ERR_STALE || gfx2_draw_close(borrow) || leaves!=1) FAIL("leave IO closes once with scan held");
    leave_rc=0;
    closing=0; scan=11;
    return 0;
}

static int lost_refresh(int fail_head)
{
    GX *g, *borrow;
    GXSurface *old, *s;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_mode(g,7) ||
        gfx2_draw_screen(g,&old) || gfx2_draw_borrow_display(g,&borrow)) FAIL("mode failure retires candidates only with a known scan (setup)");
    u32 first=scan, before=free_calls, creates=create_calls, left=leaves;
    fail_head_after_mode=fail_head; fail_session=!fail_head;
    if (gfx2_draw_mode(g,3)!=OS32_ERR_IO || fail_session || fail_next_head ||
        head_calls!=mode_heads+1 ||
        screen_calls!=mode_screens || free_calls!=before+!fail_head ||
        (!fail_head && (released!=first || frees_at_session!=before+1))) FAIL("mode failure retires candidates only with a known scan");
    fail_head_after_mode=0;
    u32 second=scan;
    if (first==second || gfx2_draw_free(old)!=OS32_ERR_STALE ||
        gfx2_draw_flush(borrow)!=OS32_ERR_STALE || gfx2_draw_screen(g,&s)!=OS32_ERR_STALE ||
        gfx2_draw_create(g,1,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s)!=OS32_ERR_STALE ||
        gfx2_draw_mode(g,7)!=OS32_ERR_STALE || create_calls!=creates+1 ||
        gfx2_draw_close(borrow) || gfx2_draw_close(g) || leaves!=left+1 ||
        frees_at_leave!=before+!fail_head || free_calls!=before+2 ||
        !((prior_released==first && released==second) ||
          (prior_released==second && released==first))) FAIL("mode failure retires candidates only with a known scan (second release)");
    return 0;
}

static int lost_mode(void)
{
    GX *g,*b;
    GXSurface *s;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_mode(g,7) ||
        gfx2_draw_borrow_display(g,&b) || gfx2_draw_screen(g,&s)) FAIL("lost mode set reads no head and frees no candidate (setup)");
    lose_on_mode=1;
    int rc=gfx2_draw_mode(g,3);
    lose_on_mode=0;
    if (rc!=OS32_ERR_IO || free_calls!=lost_frees || head_calls!=lost_heads || screen_calls!=lost_screens) FAIL("lost mode set reads no head and frees no candidate");
    if (gfx2_draw_free(s)!=OS32_ERR_STALE || gfx2_draw_flush(b)!=OS32_ERR_STALE ||
        gfx2_draw_mode(g,7)!=OS32_ERR_STALE || gfx2_draw_close(b) || gfx2_draw_close(g)) FAIL("lost mode set reads no head and frees no candidate (close)");
    return 0;
}

static int stale_mode(void)
{
    GX *g,*b;
    GXSurface *old;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_screen(g,&old) || gfx2_draw_borrow_display(g,&b)) FAIL("stale GX cannot allocate a candidate or set mode (setup)");
    u32 creates=create_calls, modes=mode_calls;
    ag++;
    if (gfx2_draw_mode(g,7)!=OS32_ERR_STALE || create_calls!=creates || mode_calls!=modes ||
        gfx2_draw_free(old)!=OS32_ERR_STALE || gfx2_draw_flush(b)!=OS32_ERR_STALE ||
        gfx2_draw_flush(g)!=OS32_ERR_STALE || gfx2_draw_close(b) || gfx2_draw_close(g)) FAIL("stale GX cannot allocate a candidate or set mode");
    return 0;
}

static int lost_close(void)
{
    GX *g;
    GXSurface *s;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_create(g,1,1,GFX2_FMT_INDEX8,GX_USAGE_REUSE,&s) ||
        last_pool!=GFX2_POOL_VRAM) FAIL("invalidated GX leaves despite VRAM free failure (VRAM setup)");
    lose_on_mode=1;
    if (gfx2_draw_mode(g,7)!=OS32_ERR_IO) FAIL("invalidated GX leaves despite VRAM free failure (mode error)");
    lose_on_mode=0;
    u32 left=leaves, before=free_calls;
    cleanup_rc=OS32_ERR_BUSY;
    leave_rc=OS32_ERR_IO;
    if (gfx2_draw_close(g)!=OS32_ERR_BUSY || leaves!=left+1 ||
        frees_at_leave!=before+1 || free_calls!=before+2) FAIL("invalidated GX leaves despite VRAM free failure");
    cleanup_rc=leave_rc=0;
    return 0;
}

static int no_config(const char *key, char *out, u32 cap) { return 0; }
static int identity(u32 *app,u32 *ledger,u32 *generation)
{
    *app=1; *ledger=2; *generation=3;
    return 0;
}

static int fixed_modes(void)
{
    static KernelAPI user = {.caller_identity=identity,.gfx2_adapter_gen=gen,
        .bootcfg_get=no_config, .gfx2_display_enter=enter,.gfx2_display_leave=leave,.gfx2_session_info=session,
        .gfx2_caps=caps,.gfx2_head_info=head,.gfx2_screen_surface=screen,.gfx2_surface_desc=describe,
        .gfx2_mode_count=count,.gfx2_mode_get=mode,.gfx2_mode_set=set_mode,
        .gfx2_surface_create=create,.gfx2_surface_free=release,.gfx2_present_draw=present,.gfx2_flip=scroll_off};
    u32 creates=create_calls, frees=free_calls;
    kapi=&user;
    selected_head=1;
    GX *attached;
    GFX2_HeadInfo info;
    u32 left=leaves, heads=head_calls;
    if (gx_enter_wm(&wm,0,&attached)!=OS32_ERR_INVAL || leaves!=left+1 ||
        head_calls!=heads+1 || gfx2_draw_attach(5,&attached) ||
        gx_head_now(attached,&info) || info.head!=1 || gx_quiesce(attached)!=OS32_ERR_INVAL ||
        gx_screen_rebind(attached)!=OS32_ERR_INVAL || gfx2_draw_close(attached) ||
        leaves!=left+1) FAIL("WM requires head zero and USER selects attached head");
    fixed_scan=1;
    for (int resident=0; resident<=1; resident++) {
        GX *g,*b;
        GXSurface *old,*same;
        selected_head=!resident;
        if ((resident ? gx_enter_wm(&wm,0,&g) : gfx2_draw_enter(0,&g)) ||
            gfx2_draw_screen(g,&old) || gfx2_draw_borrow_display(g,&b) ||
            gfx2_draw_mode(g,3) || gfx2_draw_screen(b,&same) || same!=old || gfx2_draw_close(b) ||
            gfx2_draw_mode(g,7) || active_mode!=7) FAIL("fixed packed mode through USER and WM (select)");
        if (resident && (gfx2_draw_screen(g,&same) ||
            gfx2_draw_put(same,(GXRect){0,0,1,1},pixels,2))) FAIL("fixed packed mode through USER and WM (write)");
        events=0;
        if (gfx2_draw_cursor_image(g,2,old)!=OS32_ERR_INVAL || events ||
            gfx2_draw_free(old)!=OS32_ERR_STALE || gfx2_draw_mode(g,3) || active_mode!=3 ||
            gfx2_draw_close(g) || creates!=create_calls || frees!=free_calls) FAIL("fixed packed mode through USER and WM");
    }
    GX *g;
    selected_head=0;
    if (gfx2_draw_enter(0,&g)) FAIL("present changes head only on successful mode (enter)");
    selected_head=1;
    presented_head=~0u;
    mode_rc=OS32_ERR_BUSY;
    if (gfx2_draw_mode(g,7)!=mode_rc || gfx2_draw_present(g,NULL) || presented_head!=0) FAIL("present changes head only on successful mode");
    mode_rc=0;
    if (gfx2_draw_mode(g,7) || gfx2_draw_present(g,NULL) || presented_head!=1 ||
        gfx2_draw_close(g)) FAIL("present changes head only on successful mode (new head)");
    selected_head=0;
    fixed_scan=0;
    kapi=NULL;
    return 0;
}

static int transfer(void)
{
    GX *g;
    GXSurface *s;
    u32 start=submits;
    for (u32 i=0; i<sizeof(pixels); i++) pixels[i]=(u8)(i+3);
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_screen(g,&s) ||
        gfx2_draw_put(s,(GXRect){0,0,8193,1},pixels,8193) || submits!=start+1) FAIL("owned band and synchronous readback (submit)");
    pixels[8192]=0xcc;
    if (gfx2_draw_flush(g) || image[8192]!=3 || submits!=start+2) FAIL("owned band and synchronous readback");
    if (gfx2_draw_get(s,(GXRect){8191,0,2,1},pixels,2) || pixels[0]!=2 || pixels[1]!=3 ||
        last_wait!=issued) FAIL("owned band and synchronous readback (wait)");
    start=submits;
    u32 checks=check_calls;
    u8 before=image[0];
    reject_fill=1;
    if (gfx2_draw_fill(s,(GXRect){0,0,1,1},(GXColor){GX_COLOR_INDEX,3}) ||
        gfx2_draw_put(s,(GXRect){0,0,1,1},pixels,1) || gfx2_draw_flush(g)!=OS32_ERR_NOSYS ||
        gfx2_draw_flush(g) || submits!=start+1 || check_calls!=checks+2 || image[0]!=before) FAIL("NOSYS discards the unsent queue");
    reject_fill=2;
    if (gfx2_draw_fill(s,(GXRect){0,0,1,1},(GXColor){GX_COLOR_INDEX,7}) ||
        gfx2_draw_flush(g) || image[0]!=7 || submits!=start+3 || check_calls!=checks+4) FAIL("NOSYS discards the unsent queue (retry)");
    reject_fill=0;
    if (gfx2_draw_put(s,(GXRect){0,0,1,1},pixels,1) || gfx2_draw_close(g) ||
        submits!=start+4 || image[0]!=pixels[0] || image[0]==before) FAIL("NOSYS discards the unsent queue (pixels)");
    return 0;
}

static int scratch_band(void)
{
    GX *g;
    GXSurface *s;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_screen(g,&s)) FAIL("resident CPU band via service table");
    /* Leave only one opaque pixel in the source and observe its row upload. */
    for (u32 i=0; i<sizeof(image); i++) image[i]=0;
    image[4500]=3;
    if (gfx2_draw_rotated(s,4500,0,s,0) || image[4500]!=3 || locks!=1 ||
        unlocks!=1 || released!=next_sid || gfx2_draw_close(g)) FAIL("resident CPU band via service table (release)");
    return 0;
}

static int stale_close(void)
{
    GX *g,*b;
    GXSurface *s;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_borrow_display(g,&b) || gfx2_draw_screen(g,&s)) FAIL("stale flush still unlocks frees and leaves (setup)");
    cleanup_rc=OS32_ERR_STALE;
    if (gfx2_draw_rotated(s,4500,0,s,0)!=OS32_ERR_STALE ||
        gfx2_draw_put(s,(GXRect){0,0,1,1},pixels,1)) FAIL("stale flush still unlocks frees and leaves (put)");
    u32 left=leaves, before=free_calls, attempts=unlocks;
    ag++;
    if (gfx2_draw_close(g)!=OS32_ERR_STALE || unlocks!=attempts+1 ||
        frees_at_leave!=before+1 || leaves!=left+1 || gfx2_draw_flush(b)!=OS32_ERR_STALE ||
        gfx2_draw_close(b) || leaves!=left+1) FAIL("stale flush still unlocks frees and leaves");
    cleanup_rc=0;
    return 0;
}

static int rebind(void)
{
    GX *g,*b;
    GXSurface *old,*s;
    GXRect one={0,0,1,1};
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_mode(g,7) || gfx2_draw_borrow_display(g,&b) ||
        gx_quiesce(b)!=OS32_ERR_INVAL || gx_screen_rebind(b)!=OS32_ERR_INVAL ||
        gfx2_draw_screen(b,&old) || gx_screen_rebind(g) || gfx2_draw_screen(b,&s) || s!=old ||
        gfx2_draw_create(g,1,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s) ||
        gfx2_draw_create(g,2,2,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s) ||
        gfx2_draw_put(old,one,pixels,1) || gfx2_draw_flush(b) ||
        gfx2_draw_put(old,one,pixels,1)) FAIL("rebind preserves or invalidates GX resources by generation (old surface)");
    u32 before=free_calls, sent=submits, waits=wait_calls, f;
    ag++; draw++; scan=11;
    cleanup_rc=OS32_ERR_STALE;
    if (gx_screen_rebind(g) || free_calls!=before+2 || gfx2_draw_flush(b)!=OS32_ERR_STALE ||
        gfx2_draw_free(old)!=OS32_ERR_STALE || gfx2_draw_screen(g,&s) || s==old ||
        gx_flush_prior(g,5,ag,&f) || f || submits!=sent || wait_calls!=waits) FAIL("rebind preserves or invalidates GX resources by generation");
    cleanup_rc=0;
    if (gfx2_draw_put(s,one,pixels,1) || gfx2_draw_flush(g) || submits!=sent+1 ||
        gfx2_draw_close(b) || gfx2_draw_close(g) || free_calls!=before+2) FAIL("rebind preserves or invalidates GX resources by generation (free)");
    if (gx_enter_wm(&wm,0,&g)) FAIL("rebind preserves or invalidates GX resources by generation (WM enter)");
    gen_rc=OS32_ERR_IO;
    if (gx_screen_rebind(g)!=gen_rc || gfx2_draw_flush(g)!=OS32_ERR_STALE ||
        gfx2_draw_close(g)) FAIL("rebind preserves or invalidates GX resources by generation (WM close)");
    gen_rc=0;
    return 0;
}

static int registration(void)
{
    GX *g,*b;
    GXSurface *s;
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_borrow_display(g,&b) || gfx2_draw_screen(g,&s)) FAIL("borrowed fence wait without revalidation");
    u32 before=generations, calls=wait_calls;
    if (gfx2_draw_put(s,(GXRect){0,0,1,1},pixels,1) || gfx2_draw_flush(b)) FAIL("borrowed fence wait without revalidation (flush)");
    wait_rc=OS32_ERR_BUSY;
    if (gfx2_draw_close(b)!=OS32_ERR_BUSY || wait_calls!=calls+1 || last_wait!=issued) FAIL("borrowed fence wait without revalidation (wait)");
    wait_rc=0;
    post_wait_gen=ag+1;
    if (gfx2_draw_close(b) || wait_calls!=calls+2 || last_wait!=issued ||
        gfx2_draw_flush(g) || gfx2_draw_put(s,(GXRect){0,0,1,1},pixels,1) ||
        gfx2_draw_flush(g)!=OS32_ERR_STALE || generations!=before || queries || gfx2_draw_close(g)) FAIL("borrowed fence wait without revalidation (close)");
    return 0;
}

/* D5 §5 5a-2. 1 submit, 2 wait, 3 extended, 4 image, 5 move, 6 show. */
static int layers(void)
{
    GX *owner,*borrow;
    GXSurface *s,*screen;
    GXRect one={0,0,1,1};
    GFX2_VideoOverlaySet set={.h={GFX2_EXT_OVERLAY_SET,sizeof(set)}};
    GFX2_VideoOverlayOff off={.h={GFX2_EXT_OVERLAY_OFF,sizeof(off)}};
    if (gx_enter_wm(&wm,0,&owner) || gfx2_draw_borrow_display(owner,&borrow) ||
        gfx2_draw_screen(owner,&screen) ||
        gfx2_draw_create(owner,1,1,GFX2_FMT_INDEX8,GX_USAGE_REUSE,&s)) FAIL("overlay check and execute order (setup)");
    cursor_sid=s->desc.sid;
    for (int i=0; i<2; i++) {
        GX *g=i ? borrow : owner;
        expected=&set.h;
        if (gfx2_draw_put(s,one,pixels,1) || gfx2_draw_flush(g) ||
            gfx2_draw_put(s,one,pixels,1)) FAIL("overlay check and execute order (put)");
        events=0;
        set.check=off.check=2;
        if (gfx2_draw_extended(g,NULL,NULL,NULL,&set.h)!=OS32_ERR_INVAL ||
            gfx2_draw_extended(g,NULL,NULL,NULL,&off.h)!=OS32_ERR_INVAL || events) FAIL("overlay check and execute order");
        set.check=1;
        off.check=0;
        if (gfx2_draw_extended(g,s,NULL,NULL,expected)!=OS32_ERR_INVAL ||
            gfx2_draw_extended(g,NULL,s,NULL,expected)!=OS32_ERR_INVAL ||
            gfx2_draw_extended(g,NULL,NULL,s,expected)!=OS32_ERR_INVAL || events ||
            gfx2_draw_extended(g,NULL,NULL,NULL,expected)!=OS32_ERR_NOSYS || events!=3) FAIL("overlay check and execute order (check)");
        set.check=0;
        events=0;
        if (gfx2_draw_extended(g,NULL,NULL,NULL,expected)!=OS32_ERR_NOSYS ||
            events!=123 || last_wait!=issued) FAIL("overlay check and execute order (execute)");
        events=0;
        if (gfx2_draw_extended(g,NULL,NULL,NULL,expected)!=OS32_ERR_NOSYS || events!=3) FAIL("overlay check and execute order (second check)");
        if (gfx2_draw_put(s,one,pixels,1) || gfx2_draw_flush(g) ||
            gfx2_draw_put(s,one,pixels,1)) FAIL("cursor dispatch order");
        events=0;
        if (gfx2_draw_cursor_image(g,2,screen)!=OS32_ERR_INVAL || events ||
            gfx2_draw_cursor_move(g,2,-8,9)!=OS32_ERR_NOSYS || events!=5 ||
            gfx2_draw_cursor_show(g,2,1)!=OS32_ERR_NOSYS || events!=56 ||
            gfx2_draw_cursor_image(g,2,s)!=OS32_ERR_NOSYS ||
            events!=56124 || last_wait!=issued) FAIL("cursor dispatch order (execute)");
        events=0;
        u32 before=queries;
        wait_rc=OS32_ERR_STALE;
        if (gfx2_draw_put(s,one,pixels,1) ||
            gfx2_draw_extended(g,NULL,NULL,NULL,expected)!=wait_rc ||
            events!=12 || last_wait!=issued || queries!=before) FAIL("overlay failed wait stops dispatch");
        wait_rc=0;
        expected=&off.h;
        events=0;
        if (gfx2_draw_extended(g,NULL,NULL,NULL,expected)!=OS32_ERR_NOSYS ||
            events!=23 || last_wait!=issued) FAIL("overlay failed wait stops dispatch (retry)");
    }
    if (gfx2_draw_close(borrow) || gfx2_draw_close(owner)) FAIL("overlay check and execute order (close)");
    return 0;
}

/* GUI_MODES_DESIGN §2. Source indices and DRAW bytes occupy separate ranges. */
static int colors(u32 fmt, u32 count)
{
    GX *g,*b;
    GXSurface *d,*s;
    u32 rgb=0x3498db;
    GXColor six={GX_COLOR_INDEX,6}, key={GX_COLOR_INDEX,255};
    GXRect one={0,0,1,1}, pair={0,0,2,1};
    if (gx_enter_wm(&wm,0,&g) || gfx2_draw_borrow_display(g,&b) ||
        gfx2_draw_screen(g,&d)) FAIL("DRAW index colors (screen)");
    g->session.transfer_fmt=fmt;
    g->session.colors=count;
    cpp=fmt==GFX2_FMT_RGB565 ? 2 : 4;
    if (fmt==GFX2_FMT_INDEX8) {
        if (gfx2_draw_palette(b,6,1,&rgb) || g->index_rgb || b->index_rgb ||
            gfx2_draw_fill(d,one,six) || gx_sync(g) || filled!=6) FAIL("DRAW index colors (index fill)");
    } else {
        u32 want=cpp==2 ? (0x34>>3)<<11 | (0x98>>2)<<5 | (0xdb>>3) : 0xff3498db;
        u32 initial=cpp==2 ? (14<<11)|(29<<5) : 0xff777700;
        palette_rc=count ? 0 : OS32_ERR_NOSYS;
        if (gfx2_draw_fill(d,one,six) || gx_sync(g) || filled!=initial ||
            gfx2_draw_palette(b,6,1,&rgb) || !g->index_rgb || b->index_rgb) FAIL("DRAW index colors (palette)");
        palette_rc=OS32_ERR_BUSY;
        u32 black=0;
        if (gfx2_draw_palette(g,6,1,&black)!=palette_rc ||
            gfx2_draw_fill(d,one,six) || gx_sync(g) || filled!=want) FAIL("DRAW index colors (RGB fill)");
        if (gfx2_draw_create(b,2,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s)) FAIL("DRAW index colors (create)");
        image[0]=6; image[1]=255;
        for (u32 i=8;i<16;i++) image[i]=0x55;
        if (gfx2_draw_copy(d,pair,s,pair,&key) || gx_sync(g)) FAIL("DRAW index colors (copy)");
        for (u32 i=0;i<cpp;i++) {
            if (image[8+i]!=(u8)(want>>(8*i)) || image[8+cpp+i]!=0x55) FAIL("DRAW index colors");
            image[8+i]=0;
        }
        GFX2_Composite c={.h={.code=GFX2_EXT_COMPOSITE,.bytes=sizeof(c)},
                          .rule=GFX2_RULE_SRC,.src_kind=GFX2_SRC_SURFACE,.w=1,.hgt=1};
        if (gfx2_draw_extended(b,d,s,NULL,&c.h)) FAIL("DRAW index colors (extended)");
        for (u32 i=0;i<cpp;i++) if (image[8+i]!=(u8)(want>>(8*i))) FAIL("DRAW index colors (extended bytes)");
    }
    if (gfx2_draw_close(b) || gfx2_draw_close(g)) FAIL("DRAW index colors (close)");
    return 0;
}

void _start(void)
{
    int rc=lifetime();
    if (!rc) rc=lost_refresh(0);
    if (!rc) rc=lost_refresh(1);
    if (!rc) rc=lost_mode();
    if (!rc) rc=stale_mode();
    if (!rc) rc=lost_close();
    if (!rc) rc=fixed_modes();
    if (!rc) rc=transfer();
    if (!rc) rc=scratch_band();
    if (!rc) rc=stale_close();
    if (!rc) rc=rebind();
    if (!rc) rc=layers();
    if (!rc) rc=registration();
    if (!rc) rc=colors(GFX2_FMT_INDEX8,16);
    if (!rc) rc=colors(GFX2_FMT_RGB565,0);
    if (!rc) rc=colors(GFX2_FMT_XRGB8888,256);
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
