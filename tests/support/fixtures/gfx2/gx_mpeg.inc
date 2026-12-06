/* Enter through the SDK with a DRAW supplied by the device fixture. Submission,
 * registration and fence waiting use the same HAL as the raw control. */
#include "userland/lib/gfx/v2/gx_internal.h"

static u32 sdk_draw_sid, sdk_waited, sdk_wait_adapter;
static u32 sdk_submits, sdk_count, sdk_done, sdk_fence, sdk_presents;
static u32 observe_src, observe_dst, reads, writes;
static struct observed_row {
    GXRect rect;
    u32 pitch;
    u8 first;
} read_rows[401], write_rows[401];

static int sdk_submit(u32 a,const GFX2_Op *ops,u32 n,u32 gen,u32 *done,u32 *f)
{
    sdk_submits++;
    sdk_count=n;
    int rc=gfx2_submit(a,ops,n,gen,done,f);
    sdk_done=*done;
    sdk_fence=*f;
    if (!rc) for (u32 i=0; i<n; i++) {
        const GFX2_Op *op=&ops[i];
        if (observe_src && op->op==GFX2_OP_READBACK && op->src==observe_src &&
            reads<sizeof(read_rows)/sizeof(*read_rows))
            read_rows[reads++]=(struct observed_row){{op->sx,op->sy,op->sw,op->sh},op->pitch,0};
        if (observe_dst && op->op==GFX2_OP_HOSTDATA && op->dst==observe_dst &&
            writes<sizeof(write_rows)/sizeof(*write_rows))
            write_rows[writes++]=(struct observed_row){{op->dx,op->dy,op->dw,op->dh},
                                                    op->pitch,*(const u8 *)(uptr)op->data};
    }
    return rc;
}

static void sdk_observe(u32 src,u32 dst)
{
    observe_src=src; observe_dst=dst; reads=writes=0;
}
static int sdk_enter(u32 mode,u32 *a,u32 *gen)
{
    *a = gfx2_active()->index;
    return gfx2_adapter_gen(*a,gen);
}
static u32 left_adapter, leave_calls;
static int sdk_leave(u32 adapter)
{
    left_adapter=adapter;
    leave_calls++;
    return 0;
}
static int sdk_identity(u32 *id,u32 *owner,u32 *gen)
{
    *id = gfx_screen_owner(); *owner = app.owner; *gen = app.generation;
    return 0;
}
static int sdk_session(u32 a,GFX2_SessionInfo *s)
{
    *s = (GFX2_SessionInfo){.transfer_fmt=GFX2_FMT_INDEX8,.colors=256};
    return gfx2_adapter_gen(a,&s->adapter_gen);
}
static int fail_caps;
static int sdk_caps(u32 a,GFX2_Caps *c,u32 size)
{
    if (fail_caps) { fail_caps = 0; return OS32_ERR_IO; }
    *c = (GFX2_Caps){.heads=1};
    return 0;
}
static int sdk_head(u32 a,u32 h,GFX2_HeadInfo *head)
{
    *head = (GFX2_HeadInfo){.attached=1,.head=h,.scanout_sid=sdk_draw_sid,
                          .fmt_scanout=1u<<GFX2_FMT_INDEX8};
    return 0;
}
static int sdk_screen(u32 a,u32 h,u32 role,u32 *sid)
{
    if (h || role != GFX2_ROLE_DRAW) return OS32_ERR_INVAL;
    *sid = sdk_draw_sid;
    return 0;
}
static int sdk_palette(u32 a,u32 first,u32 n,u32 *p)
{
    if (!n) return 16;
    if (first || n!=16) return OS32_ERR_INVAL;
    for (u32 i=0; i<n; i++) p[i]=i;
    p[9]=0x00ff00;
    return 0;
}
static int sdk_wait(u32 a,u32 f,u32 dl)
{
    sdk_wait_adapter = a;
    sdk_waited = f;
    return gfx2_fence_wait(a,f,dl);
}
static int sdk_mode_calls, sdk_unlock_fail, sdk_unlock_calls;

static int sdk_mode_count(u32 a,u32 h,u32 fmt) { return 1; }

static int sdk_mode_get(u32 a,u32 h,u32 fmt,u32 i,GFX2_ModeInfo *m)
{
    *m=(GFX2_ModeInfo){.id=7,.w=2,.h=2,.fmt=GFX2_FMT_INDEX8};
    return 0;
}

static int sdk_mode_set(u32 a,u32 h,u32 mask,u32 id,u32 sid)
{
    sdk_mode_calls++;
    return sid==sdk_draw_sid && id==7 ? 0 : OS32_ERR_INVAL;
}

static int sdk_unlock(u32 sid)
{
    sdk_unlock_calls++;
    return sdk_unlock_fail ? OS32_ERR_IO : gfx2_unlock(sid);
}

static int sdk_present(u32 a,u32 h,i16 x,i16 y,u16 w,u16 height)
{
    if (h || x || y || !w || !height) return OS32_ERR_INVAL;
    sdk_presents++;
    return 0;
}

static KernelAPI sdk_api = {
    .caller_identity=sdk_identity,.gfx2_display_enter=sdk_enter,.gfx2_display_leave=sdk_leave,.gfx2_adapter_gen=gfx2_adapter_gen,
    .gfx2_session_info=sdk_session,.gfx2_caps=sdk_caps,.gfx2_head_info=sdk_head,
    .gfx2_screen_surface=sdk_screen,.gfx2_surface_desc=gfx2_surface_desc,
    .gfx2_submit=sdk_submit,.gfx2_fence_wait=sdk_wait,.gfx2_fence_query=gfx2_fence_query,
    .gfx2_palette_get=sdk_palette,.gfx2_present_draw=sdk_present,
    .gfx2_surface_create=gfx2_surface_create,.gfx2_surface_free=gfx2_surface_free,
    .gfx2_lock=gfx2_lock,.gfx2_unlock=sdk_unlock,
    .gfx2_mode_count=sdk_mode_count,.gfx2_mode_get=sdk_mode_get,.gfx2_mode_set=sdk_mode_set,
};
KernelAPI *kapi = &sdk_api;

static int sdk_prefix(struct gfx2_adapter *a,u32 sid)
{
    GX *owner, *borrow;
    GXSurface *screen;
    sdk_api.gfx2_session_info=gfx2_session_info;
    fail_caps=1;
    owner=NULL;
    if (gfx2_draw_enter(0,&owner)!=OS32_ERR_IO || owner || fail_caps ||
        leave_calls!=1 || left_adapter!=a->index) return 26;
    sdk_draw_sid = sid;
    if (gfx2_draw_enter(0,&owner) || owner->session.owner_app!=(u32)gfx_screen_owner() ||
        owner->session.adapter_gen!=a->gen || gfx2_draw_borrow_display(owner,&borrow) ||
        gfx2_draw_screen(borrow,&screen)) return 21;
    sdk_api.gfx2_session_info=sdk_session;
    second_rc = 0;
    emitted = kicks = waits = 0;
    for (int i=0; i<FULL_BATCH+1; i++)
        if (gfx2_draw_fill(screen,(GXRect){0,0,1,1},(GXColor){GX_COLOR_INDEX,13})) return 22;
    if (emitted != FULL_BATCH || kicks != 1 || waits) return 23;
    if (gfx2_draw_flush(owner) || emitted != FULL_BATCH+1 || kicks != 2) return 24;
    u32 saved;
    if (gx_flush_prior(borrow,a->index,a->gen,&saved) || saved != marked || !saved ||
        gx_wait_prior(borrow,a->index,a->gen,saved) ||
        sdk_waited != marked || sdk_wait_adapter != a->index || waits ||
        emitted != FULL_BATCH+1 || kicks != 2) return 25;
    if (gx_flush_prior(owner,a->index,a->gen,&saved) || saved) return 25;
    return gfx2_draw_close(borrow) || gfx2_draw_close(owner) ? 25 : 0;
}

static const GXColor index_3={GX_COLOR_INDEX,3};
static const GXColor index_5={GX_COLOR_INDEX,5};

static int sdk_software(void *ctx,const struct gfx2_exec *ex) { return OS32_ERR_NOSYS; }

static int sdk_pixels(u32 draw,int which)
{
    sdk_draw_sid=draw;
    GX *g;
    GXSurface *s,*d;
    const GXRect one={0,0,1,1}, two={0,0,2,1};
    const u8 input[]={3,4}, bits=0x80;
    u8 out[2];
    u32 rgb[2];
    const int failed=27+which;
    if (gfx2_draw_enter(0,&g) || gfx2_draw_screen(g,&d)) return failed;
    switch (which) {
    case 0:
        if (gfx2_draw_put(d,two,input,2) || gfx2_draw_flush(g) ||
            gfx2_draw_get(d,two,out,2) || out[0]!=3 || out[1]!=4) return failed;
        break;
    case 1:
        if (gfx2_draw_mono(d,two,&bits,1,index_5,&index_3) || gfx2_draw_flush(g) ||
            gfx2_draw_get(d,two,out,2) || out[0]!=5 || out[1]!=3) return failed;
        break;
    case 2:
        if (gfx2_draw_create(g,1,1,GFX2_FMT_ARGB8888,GX_USAGE_CPU,&s) ||
            gfx2_draw_create(g,1,1,GFX2_FMT_XRGB8888,GX_USAGE_CPU,&d) ||
            gfx2_draw_fill(s,one,(GXColor){GX_COLOR_ARGB,0xff1256a3}) ||
            gfx2_draw_fill(d,one,(GXColor){GX_COLOR_ARGB,0xff000000}) ||
            gfx2_draw_alpha(d,one,s,one,255) || gfx2_draw_flush(g) ||
            gfx2_draw_get(d,one,rgb,4) || rgb[0]!=0xff1256a3) return failed;
        break;
    case 3:
        if (gfx2_draw_create(g,2,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s) ||
            gfx2_draw_fill(s,two,index_3) || gfx2_draw_fill(s,(GXRect){1,0,1,1},index_5) ||
            gfx2_draw_fill(d,two,(GXColor){GX_COLOR_INDEX,7}) ||
            gfx2_draw_copy(d,two,s,two,&index_3) || gfx2_draw_flush(g) ||
            gfx2_draw_get(d,two,out,2) || out[0]!=7 || out[1]!=5) return failed;
        break;
    case 4:
        if (gfx2_draw_create(g,2,1,GFX2_FMT_XRGB8888,GX_USAGE_CPU,&s) ||
            gfx2_draw_fill(s,one,index_3) ||
            gfx2_draw_fill(s,(GXRect){1,0,1,1},(GXColor){GX_COLOR_INDEX,16}) ||
            gfx2_draw_get(s,two,rgb,8) || rgb[0]!=0xff770077 || rgb[1]!=0xff000000)
            return failed;
        break;
    case 5:
        if (gfx2_draw_fill(d,one,(GXColor){GX_COLOR_ARGB,0xff00ff00}) ||
            gfx2_draw_get(d,one,out,1) || out[0]!=9) return failed;
        break;
    }
    if (gfx2_draw_close(g)) return failed;
    return 0;
}

static int sdk_bands(u32 draw)
{
    GX *g;
    GXSurface *s;
    static u8 packed[8192], padded[13][641], out[13][641];
    sdk_draw_sid=draw;
    if (gfx2_draw_enter(0,&g) || gfx2_draw_create(g,640,16,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s))
        return 33;
    u32 before=sdk_submits;
    packed[0]=11;
    packed[8191]=27;
    if (gfx2_draw_fill(s,(GXRect){0,0,1,1},index_3) ||
        gfx2_draw_put(s,(GXRect){0,0,512,16},packed,512) || sdk_submits!=before ||
        gfx2_draw_flush(g) || sdk_submits!=before+1 || sdk_count!=2 || sdk_done!=2 ||
        gfx2_draw_get(s,(GXRect){511,15,1,1},out,1) || out[0][0]!=27) return 33;
    for (u32 y=0; y<13; y++) {
        padded[y][0]=y+1; padded[y][639]=y+21; padded[y][640]=0xe1;
        out[y][640]=0xd2;
    }
    sdk_observe(0,s->desc.sid);
    before=sdk_submits;
    if (gfx2_draw_put(s,(GXRect){0,0,640,13},padded,641) || sdk_submits!=before+1 ||
        sdk_count!=12 || sdk_done!=12 || gfx2_draw_flush(g) || sdk_submits!=before+2 ||
        sdk_count!=1 || sdk_done!=1 || writes!=13 ||
        gfx2_draw_get(s,(GXRect){0,0,640,13},out,641)) return 34;
    for (u32 y=0; y<13; y++)
        if (write_rows[y].rect.y!=(int)y || write_rows[y].rect.h!=1 ||
            write_rows[y].pitch!=640 || out[y][0]!=y+1 || out[y][639]!=y+21 ||
            out[y][640]!=0xd2) return 34;
    sdk_observe(0,0);
    if (gfx2_draw_close(g)) return 34;
    return 0;
}

static int sdk_raster(u32 draw)
{
    GX *g;
    GXSurface *s;
    GXRaster *r;
    sdk_draw_sid=draw;
    u32 before=sdk_presents;
    if (gfx2_draw_enter(0,&g) || gfx2_draw_create(g,2,2,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s) ||
        gfx2_draw_fill(s,(GXRect){0,0,2,2},index_3) || gfx2_draw_raster_open(g,&r) ||
        gfx2_draw_raster_add(r,2,3,(GXColor){GX_COLOR_ARGB,0xff00ff00})!=OS32_ERR_INVAL ||
        gfx2_draw_raster_add(r,1,3,(GXColor){GX_COLOR_ARGB,0xff00ff00})) return 35;
    sdk_observe(s->desc.sid,draw);
    if (gfx2_draw_raster_present(r,s) || writes!=2 || sdk_presents!=before+1 ||
        write_rows[0].rect.y!=0 || write_rows[0].first!=3 ||
        write_rows[1].rect.y!=1 || write_rows[1].first!=9 ||
        gfx2_draw_raster_close(r) || gfx2_draw_close(g)) return 35;
    sdk_observe(0,0);
    return 0;
}

static int sdk_rotation(u32 draw)
{
    GX *g;
    GXSurface *s,*d;
    sdk_draw_sid=draw;
    if (gfx2_draw_enter(0,&g) || gfx2_draw_create(g,4,3,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s) ||
        gfx2_draw_create(g,12,12,GFX2_FMT_INDEX8,GX_USAGE_CPU,&d) ||
        gfx2_draw_fill(s,(GXRect){0,0,4,3},(GXColor){GX_COLOR_INDEX,0}) ||
        gfx2_draw_fill(s,(GXRect){2,0,1,1},index_5)) return 36;
    sdk_observe(s->desc.sid,d->desc.sid);
    if (gfx2_draw_rotated(d,6,6,s,128) || writes!=2 ||
        write_rows[0].rect.x!=5 || write_rows[0].rect.y!=5 || write_rows[0].rect.w!=1 ||
        write_rows[1].rect.x!=5 || write_rows[1].rect.y!=6 || write_rows[1].rect.w!=1 ||
        gfx2_draw_close(g)) return 36;
    sdk_observe(0,0);
    return 0;
}

static int sdk_canvas(struct gfx2_adapter *a)
{
    GX *g;
    GXSurface *s;
    if (gfx2_surface_create(a->index,4,400,GFX2_FMT_INDEX8,GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D,&sdk_draw_sid)) return 37;
    u32 before=sdk_presents;
    /* No native 640x200 in this fixture. */
    if (gfx2_draw_enter_200(&g,&s) ||
        gfx2_draw_fill(s,(GXRect){0,199,640,1},index_5)) return 37;
    sdk_observe(s->desc.sid,sdk_draw_sid);
    if (gfx2_draw_present_200(g,s) || reads!=200 || writes!=400 || sdk_presents!=before+1 ||
        read_rows[199].rect.y!=199 || read_rows[199].rect.h!=1 ||
        write_rows[398].rect.y!=398 || write_rows[398].first!=5 ||
        write_rows[399].rect.y!=399 || write_rows[399].first!=5 ||
        gfx2_draw_close(g) || gfx2_surface_free(sdk_draw_sid)) return 37;
    sdk_observe(0,0);
    return 0;
}

static int sdk_errors(struct gfx2_adapter *a,u32 draw)
{
    sdk_draw_sid=draw;
    for (int get=0; get<2; get++) {
        GX *g;
        GXSurface *d;
        int rc=get ? OS32_ERR_IO : OS32_ERR_INVAL;
        u8 out=0x7f;
        if (gfx2_draw_enter(0,&g) || gfx2_draw_screen(g,&d)) return 38+get;
        for (int i=0; i<2; i++)
            if (gfx2_draw_fill(d,(GXRect){0,0,1,1},index_3)) return 38+get;
        if (gfx2_draw_put(d,(GXRect){0,0,1,1},&out,1)) return 38+get;
        second_rc=rc;
        emitted=kicks=waits=0;
        u32 before=sdk_submits, prefix=a->fence.issued+1;
        int actual=get ? gfx2_draw_get(d,(GXRect){0,0,1,1},&out,1) : gfx2_draw_flush(g);
        if (actual!=rc || sdk_submits!=before+1 || sdk_count!=3 || sdk_done!=1 ||
            emitted!=2 || sdk_fence!=prefix || g->queue->fence!=prefix ||
            kicks!=(get ? 0u : 1u) || out!=0x7f ||
            gfx2_draw_flush(g)!=(get ? OS32_ERR_STALE : 0) ||
            sdk_submits!=before+1 || g->queue->count || g->queue->bytes) return 38+get;
        second_rc=0;
        if (get) {
            if (gfx2_draw_fill(d,(GXRect){0,0,1,1},index_3)!=OS32_ERR_STALE ||
                sdk_submits!=before+1 || emitted!=2) return 39;
        } else {
            if (gfx2_draw_fill(d,(GXRect){0,0,1,1},index_5) || gfx2_draw_flush(g) ||
                sdk_submits!=before+2 || sdk_count!=1 || emitted!=3 ||
                gfx2_draw_close(g)) return 38;
        }
    }
    return 0;
}

/* Inject a service failure before the actual HAL unlock changes the lock state. */
static int sdk_unlock_mode(u32 draw)
{
    sdk_draw_sid=draw;
    GX *g,*b;
    GXSurface *screen,*local,*current;
    if (gfx2_draw_enter(0,&g) || gfx2_draw_screen(g,&screen) ||
        gfx2_draw_borrow_display(g,&b) ||
        gfx2_draw_create(b,2,2,GFX2_FMT_INDEX8,GX_USAGE_CPU,&local) ||
        gfx2_draw_fill(screen,(GXRect){0,0,2,2},(GXColor){GX_COLOR_INDEX,0})) return 40;
    GXSurface *targets[]={screen,local};
    for (int i=0; i<2; i++) {
        int failed=i ? 42 : 40;
        sdk_unlock_fail=1;
        int before=sdk_unlock_calls;
        if (gfx2_draw_rotated(targets[i],1,1,screen,0)!=OS32_ERR_IO ||
            sdk_unlock_calls!=before+1 ||
            gfx2_draw_mode(g,7)!=OS32_ERR_IO || sdk_unlock_calls!=before+2 || sdk_mode_calls!=i ||
            gfx2_draw_screen(g,&current) || current!=screen) return failed;
        sdk_unlock_fail=0;
        if (gfx2_draw_mode(g,7) || sdk_unlock_calls!=before+3 || sdk_mode_calls!=i+1) return failed;
    }
    return gfx2_draw_close(b) || gfx2_draw_close(g) ? 40 : 0;
}

static u8 sdk_vram[4096];
static int sdk_kva(void *ctx,const struct gfx2_surf *s,u8 **va)
{
    *va=sdk_vram+s->heap_off;
    return 0;
}

/* The check_actual slot is reserved at K0b. Use the real submit validator
 * and software transfer on the fixture's disposable candidate. */
static int sdk_check_candidate(u32 a,u32 gen,const GFX2_Op *op,u32 *how)
{
    u32 done,f;
    int rc=gfx2_submit(a,op,1,gen,&done,&f);
    *how=done ? GFX2_HOW_SW : GFX2_HOW_NOSUPPORT;
    return rc;
}

static int sdk_reuse(struct gfx2_adapter *a,u32 draw)
{
    const GfxBackendV2 *saved=a->be;
    GfxBackendV2 sw=*saved;
    sw.check=sdk_software; sw.alloc=surf_ok; sw.kva=sdk_kva;
    a->be=&sw;
    sdk_api.gfx2_check_actual=sdk_check_candidate;
    a->caps.offset_align=1;
    sdk_draw_sid=draw;
    GX *g;
    GXSurface *s;
    if (gfx2_heap_init(&a->heap,0,sizeof(sdk_vram)) || gfx2_draw_enter(0,&g) ||
        gfx2_draw_create(g,2,2,GFX2_FMT_INDEX8,GX_USAGE_REUSE,&s) ||
        s->desc.pool!=GFX2_POOL_VRAM || gfx2_draw_close(g)) return 41;
    sdk_api.gfx2_check_actual=NULL;
    a->be=saved;
    return 0;
}

static int sdk_drawing(struct gfx2_adapter *a,u32 draw)
{
    const GfxBackendV2 *saved=a->be;
    GfxBackendV2 sw=*saved;
    sw.check=sdk_software;
    a->be=&sw;
    int rc=0;
    for (int i=0; !rc && i<6; i++) rc=sdk_pixels(draw,i);
    if (!rc) rc=sdk_bands(draw);
    if (!rc) rc=sdk_raster(draw);
    if (!rc) rc=sdk_rotation(draw);
    if (!rc) rc=sdk_canvas(a);
    if (!rc) rc=sdk_reuse(a,draw);
    if (!rc) rc=sdk_unlock_mode(draw);
    a->be=saved;
    return rc;
}
