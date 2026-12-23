/* D3 §5 D-c. The model completes queued writes only on a fence wait. */
#include "sys/platform/pc98/video/pc98_kind.h"
#define GF_DISPLAY_FENCE
#define GFX2_PACKED_CORE
#define _start session_probe
#include "gfx2_session_switch.c"
#undef _start
#include "gfx2_sw.h"
#include "extended.h"
#include "os32_gfx2_ext2d.h"

unsigned packed_frees;
int stop_results[8], direct;
enum { W = 640, H = 32, SIZE = W*H, HEAP_START = PAGE_SIZE + SIZE };
static u8 ram[SIZE], vram[HEAP_START + 4*SIZE], result[SIZE];
static unsigned allocations, releases, ram_binds, rows, shows, modes, waits, emitted;
static unsigned probes;
static int reject, refuse, bind_error, mode_error, emit_error, wait_error, check_error;
static u32 completed, pending, marked, kicked;
static u8 *target, *source;
static struct gfx2_rect region;
static u8 color;
static struct gfx2_adapter *dev;
static u32 sid, scan_id;

static int alloc_v(void *ctx, struct gfx2_surf *s)
{
    check(s->gpu_off + s->bytes <= sizeof(vram), "heap bounds");
    ++allocations;
    kmemset(vram+s->gpu_off, 0xaf, s->bytes);
    return 0;
}
static int free_v(void *ctx, struct gfx2_surf *s) { --allocations; return 0; }
static int hidden(void *ctx, const struct gfx2_surf *s, u8 **p) { return OS32_ERR_NOSYS; }
static int capable(void *ctx, const struct gfx2_exec *e)
{
    if (check_error) return check_error;
    if (e->op->op == GFX2_OP_HOSTDATA || e->op->op == GFX2_OP_READBACK) {
        check(e->clip.h == 1 && (e->clip.w == W || e->clip.w == 1), "transfer shape");
        probes |= (e->op->op == GFX2_OP_HOSTDATA ? 1u : 4u) << (e->clip.w == 1);
    }
    if (e->op->op == reject && e->clip.w == 1) return OS32_ERR_NOSYS;
    return 0;
}
static int enqueue(void *ctx, const struct gfx2_exec *e, u32 f)
{
    if (emit_error) return emit_error;
    check(!pending && !e->dst->role && (!e->src || !e->src->role), "ordinary operands");
    ++emitted;
    pending = f;
    target = vram + e->dst->gpu_off;
    source = e->src ? vram + e->src->gpu_off : NULL;
    region = e->clip;
    color = e->op->fg.v;
    return 0;
}
static int marker(void *ctx, u32 f, u32 dl)
{
    check(pending && pending == f, "fence after emit");
    marked = f;
    return 0;
}
static int kick(void *ctx)
{
    check(marked && marked == pending, "FAIL DRAW fence emission\n");
    kicked = marked;
    return 0;
}
static int state(void *ctx, u32 *done, u32 *failed) { *done = completed; *failed = 0; return 0; }
static int finish(void *ctx, u32 f, u32 dl)
{
    ++waits;
    check(pending == f, "wait dependency");
    check(marked == f, "FAIL DRAW fence emission\n");
    check(kicked == f, "FAIL DRAW kick\n");
    pending = marked = kicked = 0;
    if (wait_error) return OS32_ERR_IO;
    for (int y=0; y<region.h; ++y) {
        u8 *p = target + (region.y+y)*W + region.x;
        if (source) kmemcpy(p, source+y*W, region.w);
        else kmemset(p, color, region.w);
    }
    completed = f;
    return 0;
}

static int bind_model(void *ctx, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    struct gfx2_surf *v = out->backing;
    check(!pending, "zero complete before bind");
    if (bind_error) return OS32_ERR_NOSPC;
    if (refuse) v = NULL;
    if (!v) ++ram_binds;
    else check(!v->scan_ref && v->owner == LEDGER_OWNER_KERNEL, "private backing");
    *out = (struct native_screen){.display_fmt=m->fmt, .transfer_fmt=m->fmt,
        .ctx=v ? vram+v->gpu_off : ram, .draw={.fmt=m->fmt, .w=W, .h=H, .pitch=W,
        .bytes=SIZE, .pool=v ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM,
        .gpu_off=v ? v->gpu_off : 0, .kva=v ? NULL : ram}};
    return 0;
}
static void release_model(void *ctx) { ++releases; }
static int transfer(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    check(!pending, "rows dependency");
    ++rows;
    for (int y=0; y<r->h; ++y) {
        u8 *line = (u8 *)ctx + (r->y+y)*W + r->x;
        if (write) kmemcpy(line, p+y*pitch, r->w);
        else kmemcpy(p+y*pitch, line, r->w);
    }
    return 0;
}
static int show(void *ctx, const struct gfx2_rect *r)
{
    check(!pending && r->x == 2 && r->y == 1 && r->w == 3 && r->h == 1, "dirty clip");
    ++shows;
    return 0;
}
static int unsupported(void *ctx, const struct gfx2_exec *e, u32 *how)
{ *how = GFX2_HOW_NOSUPPORT; return 0; }
static int modes_for(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *m)
{
    if (fmt != GFX2_FMT_INDEX8 || i) return OS32_ERR_INVAL;
    *m = (GFX2_ModeInfo){.id=1, .w=W, .h=H, .fmt=fmt};
    return 0;
}
static int head_info(void *ctx, u32 h, GFX2_HeadInfo *out)
{ *out = (GFX2_HeadInfo){.attached=1,.mode_id=1,.connector_mask=1}; return 0; }
static int connector(void *ctx,u32 i,GFX2_ConnectorInfo *out)
{ *out = (GFX2_ConnectorInfo){.possible_heads=1}; return 0; }
static int change(void *ctx,u32 h,u32 mask,const GFX2_ModeInfo *m,const struct gfx2_surf *s)
{ check(!pending, "wait before physical change"); ++modes; return mode_error; }
static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    __builtin_trap();
}

static struct native_ops ops = {.native_mode=modes_for, .bind_screen=bind_model,
    .check_native=unsupported, .rows=transfer, .present=show, .front_row=front_row};

int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    __builtin_trap();
}

int copy_caller_bytes(const struct caller_access *c, const void *p, void *out, u32 n)
{ kmemcpy(out,p,n); return 1; }
static int issue(GFX2_Op op)
{
    u32 done, f;
    return gfx2_submit(0,&op,1,dev->gen,&done,&f);
}
static int masked(GFX2_Op op, u32 mask)
{
    struct gfx2_ext_caller caller = {.access={.owner=owner,.app_id=owner}};
    GFX2_MaskedRop m = {.h={1,sizeof(m)}, .op=op, .planemask=mask};
    return gfx2_extended_for(&caller,0,dev->gen,&m.h);
}
static int rebind(void) { return gfx2_mode_set(0,0,1,1,scan_id); }
static void current(int video)
{
    unsigned used=0;
    for (u32 i=0;i<dev->heap.n;i++) if (dev->heap.blk[i].used) used++;
    check(used==allocations,"heap and provider agree");
    GFX2_SurfaceDesc desc;
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid) && !gfx2_surface_desc(sid,&desc) &&
          desc.pool == (video ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM) &&
          allocations == 1+video, "pool and reservations");
}
#ifndef LAYER_BASE_TEST
void _start(void)
{
    v2.enum_mode=modes_for; v2.enum_head=head_info; v2.enum_conn=connector; v2.mode_set=change;
    v2.alloc=alloc_v; v2.release=free_v; v2.kva=hidden; v2.check=capable; v2.emit=enqueue;
    v2.kick=kick; v2.fence_emit=marker; v2.fence_state=state; v2.fence_wait=finish;
    DISPLAY_FALLBACK_BACKEND->native_ops=&ops;
    DISPLAY_FALLBACK_BACKEND->native_release=release_model;
    setup(SIZE);
    dev = gfx2_active();
    dev->caps = (GFX2_Caps){.connectors=1,.max_w=W,.max_h=H,.max_pitch=W,
        .pitch_align=1,.offset_align=1,.scanout_align=1,.fmt_surface=1u<<GFX2_FMT_INDEX8};
    provider.scan_pool=GFX2_POOL_VRAM;
    provider.v1->policy=GFX_POLICY_DIRECT;
    /* setup reserves the DISPLAY alias at page 1. The candidate is not a scan until rebind. */
    check(!gfx2_heap_init(&dev->heap,HEAP_START,sizeof(vram)-HEAP_START) &&
          !gfx2_surface_create(0,W,H,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,GFX2_USE_SCANOUT|GFX2_USE_RENDER2D,&scan_id),"scan");
    current(1);
    check(probes==15 && !ram_binds && !page_used && !dev->head[0].binding.alias->kva,
          "bidirectional transfers without RAM pages");
    GFX2_Op get = {.op=GFX2_OP_READBACK,.src=sid,.sw=W,.sh=H,.pitch=W,.data=(u32)result};
    kmemset(result,0xaf,SIZE);
    check(!issue(get),"GET");
    for (unsigned i=0;i<SIZE;i++) check(!result[i],"zero pixels");
    struct gfx2_binding *b = &dev->head[0].binding;
    GFX2_Op fill = {.op=GFX2_OP_FILL,.dst=sid,.rop=GFX2_ROP_PATCOPY,.fg={7,0},
        .dw=8,.dh=4,.flags=GFX2_F_CLIP,.cx=2,.cy=1,.cw=3,.ch=1};
    u32 how, before = rows;
    check(!gfx2_check_actual(0,dev->gen,&fill,&how) && how==GFX2_HOW_HW &&
          !issue(fill) && pending && b->backing->last_write==pending && rows==before,"HW fill");
    check(!gfx2_present_draw(0,0,0,0,W,H) && shows==1,"present waits");
    check(!b->backing->last_write,"FAIL DRAW present retires write\n");
    check(!issue(fill) && !issue(get) && result[W+2]==7 && !result[W+5],"GET waits");
    check(!gfx2_present_draw(0,0,0,0,W,H) && shows==2,"GET keeps dirty");
    before=rows;
    fill.fg.v=8;
    check(!masked(fill,255) && rows==before && b->backing->last_write==completed &&
          !gfx2_present_draw(0,0,0,0,W,H) && shows==3,"gfx2_extended clipped dirty");
    check(!issue(get) && result[W+2]==8 && !result[W+5],"gfx2_extended pixels");
    GFX2_Op copy = {.op=GFX2_OP_COPY,.src=sid,.dst=scan_id,.rop=GFX2_ROP_SRCCOPY,
        .sw=3,.dw=3,.sh=1,.dh=1};
    check(!masked(copy,255) && b->backing->last_read==completed &&
          !gfx2_present_draw(0,0,0,0,W,H) && shows==3,"gfx2_extended source only");
    before=emitted;
    unsigned row_count=rows;
    fill.fg.v=11;
    check(!masked(fill,15) && emitted==before && rows==row_count+2 &&
          vram[b->backing->gpu_off+W+2]==11,"partial mask rows");
    fill.fg.v=8;
    check_error=OS32_ERR_NOSYS;
    check(!masked(fill,255) && emitted==before && rows==row_count+3 &&
          vram[b->backing->gpu_off+W+2]==8,"unsupported HW rows");
    check(!gfx2_present_draw(0,0,0,0,W,H) && shows==4,"rows clipped dirty");
    row_count=rows;
    check_error=OS32_ERR_NOSPC;
    check(masked(fill,255)==check_error && emitted==before && rows==row_count &&
          !gfx2_present_draw(0,0,0,0,W,H) && shows==4,"check error");
    check_error=0;
    copy.dst=sid;
    copy.dx=2; copy.dy=1;
    check(!issue(copy) && pending && b->backing->last_write==pending &&
          !gfx2_present_draw(0,0,0,0,W,H) && shows==5,"HW copy");
    copy.flags=GFX2_F_SRCKEY; copy.skey.v=copy.skey.x=9;
    before=emitted;
    row_count=rows;
    check(!masked(copy,255) && emitted==before && rows==row_count+2,"keyed gfx2_extended");
    before=rows;
    check(!issue(fill) && !issue(copy) && rows>before && !pending,"keyed rows");
    u8 bit=0x80;
    GFX2_Op mono={.op=GFX2_OP_MONO,.dst=sid,.dw=2,.dh=1,.fg={4,0},
        .bg={0,GFX2_CX_TRANSPARENT},.pitch=1,.data=(u32)&bit};
    copy.flags=0; copy.skey.v=copy.skey.x=0; copy.dst=scan_id;
    before=rows;
    check(!issue(copy) && pending && !issue(mono) && rows>before && !pending,"read before write");
    check(!b->backing->last_read,"rows retire read");
    check(!issue(get) && result[0]==4 && !result[1] && !result[W+2],"sparse pixels");

    bind_error=1;
    check(rebind()==OS32_ERR_NOSPC && allocations==2,"bind rollback");
    bind_error=0;
    mode_error=OS32_ERR_BUSY;
    before=releases;
    check(rebind()==mode_error && releases==before+1 && allocations==2,"abort");
    mode_error=0;
    check(!issue(fill) && !rebind(),"ordered rebind");
    current(1);
    fill.dst=sid;
    before=modes;
    check(!issue(fill),"issue before loss");
    wait_error=1;
    u32 gen=dev->gen;
    check(rebind()==OS32_ERR_IO && modes==before && dev->gen!=gen &&
          dev->state==GFX2_AD_LOST && b->alias->sid==sid,"old wait fault");
    wait_error=0;
    check(!rebind() && modes==before+1 && dev->state==GFX2_AD_OK,"first retry");
    current(0);
    check(!rebind(),"new generation");
    current(1);
    mode_error=OS32_ERR_IO;
    stop_results[stop_calls]=OS32_ERR_IO;
    before=releases;
    check(rebind()==mode_error && dev->state==GFX2_AD_LOST_HELD &&
          allocations==3 && releases==before+1 && b->backing,"held abort");
    mode_error=0;
    check(!rebind(),"recover held");
    current(0);
    for (unsigned i=0;i<8;i++) {
        provider.v1->policy=i==0 ? GFX_POLICY_SHADOW : GFX_POLICY_DIRECT;
        provider.scan_pool=i==1 ? GFX2_POOL_SYSMEM : GFX2_POOL_VRAM;
        reject=i==2 ? GFX2_OP_READBACK : i==3 ? GFX2_OP_HOSTDATA : 0;
        refuse=i==4;
        emit_error=i==5 ? OS32_ERR_NOSYS : i==6 ? OS32_ERR_INVAL : 0;
        u32 extra[3];
        if (i==7) for (int j=0;j<3;j++) check(!gfx2_surface_create(0,W,H,GFX2_FMT_INDEX8,
            GFX2_POOL_VRAM,GFX2_USE_RENDER2D,&extra[j]),"fill heap");
        check(!rebind(),"fallback bind");
        if (i==7) for (int j=0;j<3;j++) check(!gfx2_surface_free(extra[j]),"release heap");
        current(0);
    }
    for (int i=0;i<2;i++) {
        emit_error=i ? OS32_ERR_IO : 0;
        wait_error=!i;
        before=packed_frees;
        check(rebind()==OS32_ERR_IO && dev->state==GFX2_AD_LOST && allocations==1 &&
              packed_frees==before+1 && !dev->fence.reserved,"zero fault cleanup");
        emit_error=wait_error=0;
        check(!rebind(),"zero recovery");
        current(0);
    }
    check(!rebind(),"bind before rows fault");
    current(1);
    fill.dst=sid;
    get.src=sid;
    before=rows;
    check(!issue(fill),"pending rows");
    wait_error=1;
    GFX2_Op batch[] = {get, fill};
    unsigned sent=emitted;
    u32 done, fence;
    check(gfx2_submit(0,batch,2,dev->gen,&done,&fence)==OS32_ERR_IO && !done &&
          rows==before && emitted==sent && dev->state==GFX2_AD_LOST,"rows fault");
    check(gfx2_commit_bound(b,(GXRect){0,0,W,H})==OS32_ERR_STALE && dev->state==GFX2_AD_LOST,"failed interval");
    wait_error=0;
    check(!rebind(),"rows recovery");
    check(!rebind(),"last bind");
    current(1);
    fill.dst=sid;
    check(!issue(fill),"pending leave");
    before=waits;
    gui=0;
    check(!gfx2_display_leave(0) && waits==before && allocations>=1,"leave without wait");
    unsigned held=allocations;
    check(!gfx2_fence_wait(0,pending,1000) && !gfx2_fence_query(0,&how,&gen) &&
          allocations+1==held,"drain after completion");
    passed();
}
#endif
int ring3_user_range_ok(u32 address,u32 size) { __builtin_trap(); }
int ring3_user_range_writable(u32 address,u32 size) { __builtin_trap(); }
int gfxsync_flush(GfxSyncCtx *ctx) { __builtin_trap(); }
int gfxsync_read_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,u8 *dst,u32 pitch) { __builtin_trap(); }
int gfxsync_write_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,const u8 *src,u32 pitch) { __builtin_trap(); }
u32 paging_pte_flags(u32 va) { return 0; }
int paging_gfx2_map(struct addrspace *as,u32 va,u32 pa,u32 n,u32 flags) { __builtin_trap(); }
int gfx2_gart_pfns(const struct gfx2_surf *s,const u32 **pages,u32 *n) { __builtin_trap(); }
