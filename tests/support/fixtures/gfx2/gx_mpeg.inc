/* Enter through the SDK with a DRAW supplied by the device fixture. Submission,
 * registration and fence waiting use the same HAL as the raw control. */
#include "userland/lib/gfx/v2/gx_internal.h"
#include "os32_gfx2_mpeg.h"

static u32 sdk_identities, sdk_wait_calls;
static u32 sdk_draw_sid, sdk_waited, sdk_wait_adapter;
static u32 sdk_mode_draw;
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
static int no_config(const char *key, char *out, u32 cap) { return 0; }
static int sdk_identity(u32 *id,u32 *owner,u32 *gen)
{
    sdk_identities++;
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
    *sid = sdk_mode_draw ? sdk_mode_draw : sdk_draw_sid;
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
static struct gfx2_surf *wait_plane;
static int pixel_at_wait;

static int sdk_wait(u32 a,u32 f,u32 dl)
{
    if (wait_plane) pixel_at_wait=wait_plane->kva[0];
    sdk_wait_calls++;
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

/* A mode change ends scrolling, which these probes never start. */
static int sdk_scroll_off(u32 a, u32 h, u32 sid, u32 flags, u32 timeout) { return 0; }
static int sdk_mode_set(u32 a,u32 h,u32 mask,u32 id,u32 sid)
{
    sdk_mode_calls++;
    if (sid!=sdk_draw_sid || id!=7) return OS32_ERR_INVAL;
    if (!sdk_mode_draw) return 0;
    /* Reuse the DRAW slot so the real HAL supplies the next sid and generation. */
    int rc=gfx2_surface_free(sdk_mode_draw);
    return rc ? rc : gfx2_surface_create(a,2,2,GFX2_FMT_INDEX8,GFX2_POOL_SYSMEM,
                                        GFX2_USE_RENDER2D,&sdk_mode_draw);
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

static int sdk_extended(u32 a,u32 gen,const GFX2_ExtHeader *h)
{
    return h->code==GFX2_EXT_LIST ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
}

static KernelAPI sdk_api = {
    .caller_identity=sdk_identity,.bootcfg_get=no_config, .gfx2_display_enter=sdk_enter,.gfx2_display_leave=sdk_leave,.gfx2_adapter_gen=gfx2_adapter_gen,
    .gfx2_session_info=sdk_session,.gfx2_caps=sdk_caps,.gfx2_head_info=sdk_head,
    .gfx2_screen_surface=sdk_screen,.gfx2_surface_desc=gfx2_surface_desc,
    .gfx2_submit=sdk_submit,.gfx2_fence_wait=sdk_wait,.gfx2_fence_query=gfx2_fence_query,
    .gfx2_palette_get=sdk_palette,.gfx2_present_draw=sdk_present,.gfx2_flip=sdk_scroll_off,
    .gfx2_surface_create=gfx2_surface_create,.gfx2_surface_free=gfx2_surface_free,
    .gfx2_extended=sdk_extended,
    .gfx2_lock=gfx2_lock,.gfx2_unlock=sdk_unlock,
    .gfx2_mode_count=sdk_mode_count,.gfx2_mode_get=sdk_mode_get,.gfx2_mode_set=sdk_mode_set,
};
KernelAPI *kapi = &sdk_api;

static u32 raw_completed, raw_waited;

static int raw_state(void *ctx,u32 *completed,u32 *failed)
{
    *completed=raw_completed;
    *failed=0;
    return 0;
}

static int raw_wait(void *ctx,u32 f,u32 dl)
{
    raw_waited++;
    reference[0]=93;
    raw_completed=f;
    return 0;
}

static int sdk_raw(struct gfx2_adapter *a,GX *g,GFX2_MpegHead cmd,const u32 src[3])
{
    GFX2_MpegItem item={.pred=GFX2_MPEG_PRED_FRAME, .tap={{{.ref=1}}}};
    cmd.src[0]=cmd.dst;
    GFX2_SurfaceDesc d;
    for (int i=0; i<3; ++i) {
        if (gfx2_surface_desc(src[i],&d)) return 56;
        cmd.src[0].p[i]=(GFX2_VideoRef){src[i],d.gen};
    }
    int lookup;
    struct gfx2_surf *in=gfx2_surf_get(src[0],app.owner,&lookup);
    if (!in) return 56;
    in->kva[0]=17;
    struct gfx2_surf *out[3];
    for (int i=0; i<3; ++i) {
        out[i]=gfx2_surf_get(cmd.dst.p[i].sid,app.owner,&lookup);
        if (!out[i]) return 56;
        kmemset(out[i]->kva,0xa5,out[i]->bytes);
    }
    u32 wrong;
    if (gfx2_surface_create(a->index,1,1,GFX2_FMT_XRGB8888,GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D,&wrong) || gfx2_surface_desc(wrong,&d)) return 56;
    GFX2_VideoRef last=cmd.src[0].p[2];
    cmd.src[0].p[2]=(GFX2_VideoRef){wrong,d.gen};
    if (gfx2_mpeg_items(g,&cmd,&item,1,NULL)!=OS32_ERR_INVAL || gfx2_surface_free(wrong)) return 56;
    for (int p=0; p<3; ++p)
        for (u32 i=0; i<out[p]->bytes; ++i)
            if (out[p]->kva[i]!=0xa5) return 56;
    cmd.src[0].p[2]=last;

    const GfxBackendV2 *saved=a->be;
    GfxBackendV2 delayed=*saved;
    delayed.fence_state=raw_state;
    delayed.fence_wait=raw_wait;
    raw_completed=a->fence.issued;
    a->be=&delayed;
    GFX2_Op op={.op=GFX2_OP_FILL,.dst=src[0],.rop=GFX2_ROP_PATCOPY,.fg.v=93,.dw=1,.dh=1};
    u32 done,f,nw=sdk_wait_calls;
    int failed=gfx2_submit(a->index,&op,1,a->gen,&done,&f) || done!=1 ||
        !f || in->last_write!=f || reference!=in->kva || in->kva[0]!=17 || raw_waited ||
        gfx2_mpeg_items(g,&cmd,&item,1,NULL)!=1 || sdk_wait_calls!=nw || raw_waited!=1 ||
        raw_completed!=f || out[0]->kva[0]!=93;
    a->be=saved;
    return failed ? 57 : 0;
}

static int sdk_prefix(struct gfx2_adapter *a,const u32 src[3],const u32 dst[3])
{
    GX *owner, *borrow;
    GXSurface *screen;
    sdk_api.gfx2_session_info=gfx2_session_info;
    fail_caps=1;
    owner=NULL;
    if (gfx2_draw_enter(0,&owner)!=OS32_ERR_IO || owner || fail_caps ||
        leave_calls!=1 || left_adapter!=a->index) return 26;
    sdk_draw_sid = src[0];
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
    GFX2_MpegHead cmd = {.dst={.fmt=3,.w=16,.h=16}, .dc_precision=3,
                         .matrix={{[0 ... 63]=16}}};
    GFX2_MpegItem item = {.scale=1,.cbp=63,.n={1,1,1,1,1,1}};
    u32 level[6]={GFX2_MPEG_WORD(0,81)};
    for (int i=0; i<3; ++i) {
        GFX2_SurfaceDesc d;
        if (gfx2_surface_desc(dst[i],&d)) return 55;
        cmd.dst.p[i]=(GFX2_VideoRef){dst[i],d.gen};
    }
    u32 saved, calls=sdk_identities, nw=sdk_wait_calls, submits=sdk_submits;
    if (gx_flush_prior(borrow,a->index,a->gen,&saved) || saved != marked || !saved)
        return 25;
    int lookup;
    struct gfx2_surf *plane=gfx2_surf_get(dst[0],app.owner,&lookup);
    if (!plane) return 55;
    plane->kva[0]=77;
    wait_plane=plane;
    pixel_at_wait=-1;
    int rc=gfx2_mpeg_items(borrow,&cmd,&item,1,level);
    wait_plane=NULL;
    if (rc!=1 || pixel_at_wait!=77 || plane->kva[0]!=10 ||
        sdk_submits!=submits || sdk_wait_calls!=nw+1) return 55;
    if (sdk_identities!=calls+3 ||
        sdk_waited != marked || sdk_wait_adapter != a->index || waits ||
        emitted != FULL_BATCH+1 || kicks != 2) return 25;
    if (gx_flush_prior(owner,a->index,a->gen,&saved) || saved ||
        gx_flush_prior(owner,a->index,a->gen+1,&saved)!=OS32_ERR_STALE ||
        gx_wait_prior(borrow,a->index+1,a->gen,0)!=OS32_ERR_STALE ||
        gx_wait_prior(borrow,a->index,a->gen,marked)!=OS32_ERR_STALE ||
        sdk_identities!=calls+7 || sdk_wait_calls!=nw+1) return 25;
    rc=sdk_raw(a,borrow,cmd,src);
    if (rc) return rc;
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
        u32 before=sdk_submits, prefix=a->fence.issued+1, saved;
        int actual=get ? gfx2_draw_get(d,(GXRect){0,0,1,1},&out,1) : gfx2_draw_flush(g);
        if (actual!=rc || sdk_submits!=before+1 || sdk_count!=3 || sdk_done!=1 ||
            emitted!=2 || sdk_fence!=prefix ||
            kicks!=(get ? 0u : 1u) || out!=0x7f ||
            gx_flush_prior(g,a->index,g->ag,&saved) || saved!=prefix ||
            sdk_submits!=before+1) return 38+get;
        second_rc=0;
        if (get) {
            if (gfx2_draw_fill(d,(GXRect){0,0,1,1},index_3) ||
                gfx2_draw_flush(g)!=OS32_ERR_STALE || sdk_submits!=before+2 || emitted!=2) return 39;
        } else {
            u32 nw=sdk_wait_calls;
            if (gfx2_draw_present(g,NULL) || sdk_wait_calls!=nw+1 || sdk_waited!=prefix ||
                gfx2_draw_fill(d,(GXRect){0,0,1,1},index_5) || gfx2_draw_flush(g) ||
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
    GXRect one={0,0,1,1};
    if (gfx2_surface_create(gfx2_active()->index,2,2,GFX2_FMT_INDEX8,GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D,&sdk_mode_draw) || gfx2_draw_enter(0,&g)) return 40;
    for (int i=0; i<2; i++) {
        int failed=i ? 42 : 40;
        if (gfx2_draw_screen(g,&screen) || gfx2_draw_borrow_display(g,&b) ||
            gfx2_draw_create(b,2,2,GFX2_FMT_INDEX8,GX_USAGE_CPU,&local) ||
            gfx2_draw_fill(screen,(GXRect){0,0,2,2},(GXColor){GX_COLOR_INDEX,0})) return failed;
        sdk_unlock_fail=1;
        int before=sdk_unlock_calls;
        if (gfx2_draw_rotated(i ? local : screen,1,1,screen,0)!=OS32_ERR_IO ||
            sdk_unlock_calls!=before+1 ||
            gfx2_draw_mode(g,7)!=OS32_ERR_IO || sdk_unlock_calls!=before+2 || sdk_mode_calls!=i ||
            gfx2_draw_screen(g,&current) || current!=screen) return failed;
        sdk_unlock_fail=0;
        u32 a,ag,sid,gen,next,sg;
        u8 pixel;
        if (gx_bound_identity(screen,&a,&ag,&sid,&gen) ||
            gfx2_draw_mode(g,7) || sdk_unlock_calls!=before+3 || sdk_mode_calls!=i+1 ||
            gfx2_draw_fill(screen,one,index_3)!=OS32_ERR_STALE ||
            gfx2_draw_flush(b)!=OS32_ERR_STALE || gfx2_draw_close(b) ||
            gfx2_draw_screen(g,&current) || gx_bound_identity(current,&a,&ag,&next,&sg) ||
            next==sid || sg<=gen || gfx2_draw_fill(current,one,index_5) ||
            gfx2_draw_get(current,one,&pixel,1) || pixel!=5) return failed;
    }
    if (gfx2_draw_close(g) || gfx2_surface_free(sdk_mode_draw)) return 40;
    sdk_mode_draw=0;
    return 0;
}

static u8 sdk_vram[4096];
static int sdk_kva(void *ctx,const struct gfx2_surf *s,u8 **va)
{
    *va=sdk_vram+s->heap_off;
    return 0;
}

static int sdk_invisible(void *ctx,const struct gfx2_surf *s,u8 **va)
{
    return OS32_ERR_NOSYS;
}

/* A provider refusing keyed COPY still leaves the visible pair to HAL SW.
 * Count checks too: even a rejected extra submit would revisit the provider. */
static u32 keyed_checks;
static int reject_key(void *ctx,const struct gfx2_exec *ex)
{
    if (ex->op->flags & GFX2_F_SRCKEY) keyed_checks++;
    return OS32_ERR_NOSYS;
}

static int keyed_queries(struct gfx2_adapter *a,GfxBackendV2 *sw,u32 src)
{
    u32 hidden, visible, how, done, f;
    sw->check=reject_key;
    sw->kva=sdk_invisible;
    if (gfx2_surface_create(a->index,1,1,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_RENDER2D,&hidden) ||
        gfx2_surface_create(a->index,1,1,GFX2_FMT_INDEX8,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&visible)) return 53;
    GFX2_Op copy={.op=GFX2_OP_COPY,.flags=GFX2_F_SRCKEY,.rop=GFX2_ROP_SRCCOPY,
                  .skey={3,3},.src=src,.dst=hidden,.sw=1,.sh=1,.dw=1,.dh=1};
    if (gfx2_check_actual(a->index,a->gen,&copy,&how) || how!=GFX2_HOW_NOSUPPORT ||
        keyed_checks!=1) return 53;
    copy.dst=visible;
    if (gfx2_check_actual(a->index,a->gen,&copy,&how) || how!=GFX2_HOW_SW ||
        keyed_checks!=2) return 53;

    /* A raw batch with pattern state cannot retry the independent prefix. */
    u8 bits[8]={0xff}, pixel=0x7f;
    GFX2_Op raw[]={
        {.op=GFX2_OP_SET_PATTERN,.data=(u32)bits,.fg.v=5},
        {.op=GFX2_OP_FILL,.flags=GFX2_F_PAT,.rop=GFX2_ROP_PATCOPY,.dst=visible,.dw=1,.dh=1},
        copy
    };
    raw[2].dst=hidden;
    GFX2_Op get={.op=GFX2_OP_READBACK,.src=visible,.sw=1,.sh=1,.data=(u32)&pixel,.pitch=1};
    if (gfx2_submit(a->index,raw,3,a->gen,&done,&f)!=OS32_ERR_NOSYS || done ||
        keyed_checks!=3 || gfx2_submit(a->index,&get,1,a->gen,&done,&f) || done!=1 || pixel ||
        gfx2_surface_free(hidden) || gfx2_surface_free(visible)) return 54;
    return 0;
}

static int sdk_reuse(struct gfx2_adapter *a,u32 draw)
{
    const GfxBackendV2 *saved=a->be;
    GfxBackendV2 sw=*saved;
    sw.check=sdk_software; sw.alloc=surf_ok; sw.kva=sdk_kva;
    a->be=&sw;
    sdk_api.gfx2_check_actual=gfx2_check_actual;
    a->caps.offset_align=1;
    sdk_draw_sid=draw;
    GX *g;
    GXSurface *s;
    if (gfx2_heap_init(&a->heap,0,sizeof(sdk_vram)) || gfx2_draw_enter(0,&g) ||
        gfx2_draw_create(g,2,2,GFX2_FMT_INDEX8,GX_USAGE_REUSE,&s) ||
        s->desc.pool!=GFX2_POOL_VRAM || gfx2_draw_close(g)) return 41;
    int rc=keyed_queries(a,&sw,draw);
    sdk_api.gfx2_check_actual=NULL;
    a->be=saved;
    return rc;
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
