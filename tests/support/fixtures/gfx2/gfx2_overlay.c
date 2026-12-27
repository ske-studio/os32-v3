#define WATCH_LAYER_ALLOC
#define LAYER_BASE_TEST
#include "gfx2_draw_backing.c"
#include "layer_private.h"
#include "gfx2_exec.h"
#include "overlay.h"

static unsigned plans, decisions, outputs, mask = 1;
static struct gfx2_ext_caller caller;
static GFX2_VideoOverlaySet set;
static GFX2_VideoOverlayOff off = {.h = {5, 16}};
static u8 data[3][32];
static struct gfx2_surf *plane;

int __real_video_plan_input(u32, u32, const struct caller_access *, const GFX2_VideoFrame *,
                            struct video_plan *);
int __wrap_video_plan_input(u32 a, u32 g, const struct caller_access *c,
                            const GFX2_VideoFrame *f, struct video_plan *p)
{
    ++plans;
    return __real_video_plan_input(a, g, c, f, p);
}

int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 n)
{
    kmemcpy(dst, src, n);
    return 1;
}

int __wrap_check_caller_read_range(const struct caller_access *c, const void *src, u32 n)
{
    return (uptr)src >= (uptr)data && (uptr)src + n <= (uptr)data + sizeof(data);
}

static int failed_writer(void *ctx, u32 *done, u32 *failed)
{
    *done = 0;
    *failed = 1;
    return OS32_ERR_IO;
}

static int heads(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    *out = (GFX2_HeadInfo){.attached = (mask >> head) & 1};
    return 0;
}

static int choose(void *ctx, const struct layer_candidate *c, u32 *how)
{
    ++decisions;
    *how = GFX2_HOW_SW;
    return 0;
}

static const struct layer_io io = {.check = choose};

static int band(void *ctx, const struct gfx2_rect *r)
{
    return transfer(ctx, 0, r, scan + r->y*W+r->x, W);
}

static int line(void *ctx, int x, int y, u32 n, const void *in)
{
    outputs += n;
    kmemcpy(scan + y*W+x, in, n);
    return 0;
}

static int run(GFX2_ExtHeader *cmd, u32 query)
{
    if (cmd == &set.h) set.check = query;
    else off.check = query;
    taking_layer = 1;
    int rc = gfx2_extended_for(&caller, 0, dev->gen, cmd);
    taking_layer = 0;
    return rc;
}

static void caps(u32 code, u32 hw, u32 sw)
{
    GFX2_ExtCaps result;
    check(!gfx2_ext_caps_for(&caller, 0, dev->gen, code, &result) &&
          result.hw == hw && !result.now_hw && result.now_sw == sw && result.exact == sw,
          "overlay caps");
}

static void frame(u32 f, u32 k)
{
    set = (GFX2_VideoOverlaySet){.h={4,sizeof(set)}, .f={.fmt=f,.w=4,.h=2},
        .src={1,0,3,2}, .target={-1,0,3,2}, .filter=k};
    unsigned n = f < 3 ? 1 : f == 5 ? 2 : 3;
    for (unsigned i = 0; i < n; ++i) {
        unsigned id = 40+i;
        struct gfx2_surf *p = &gfx2_surfs[id];
        *p = (struct gfx2_surf){.sid=id,.gen=7,.state=GFX2_ST_IDLE,.owner=caller.access.owner,
            .pool=GFX2_POOL_SYSMEM,.bytes=32,.pitch=8,.kva=data[i],
            .fmt=f<3 ? GFX2_FMT_XRGB8888 : i && f==5 ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8,
            .w=f<3 || i ? 2 : 4,.h=i ? 1 : 2};
        set.f.p[i] = (GFX2_VideoRef){id,7};
        kmemset(data[i],128,32);
    }
    plane = &gfx2_surfs[40];
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 4; ++x)
            data[0][8*y+(f<3 ? 2*x+(f==2) : x)] = x==2 ? 235 : 16;
}

void _start(void)
{
    ops.present = band;
    ops.front_row = line;
    DISPLAY_FALLBACK_BACKEND->native_ops = &ops;
    DISPLAY_FALLBACK_BACKEND->native_release = release_model;
    setup(SIZE);
    dev = gfx2_active();
    v2.enum_head = heads;
    caller.access = (struct caller_access){.owner=owner,.app_id=gfx_screen_owner()};
    GFX2_ModeInfo m = {.w=W,.h=H,.id=1,.fmt=GFX2_FMT_INDEX8};
    frame(3,1);
    caps(4,0,0);
    check(run(&set.h,1)==0 && run(&set.h,0)==OS32_ERR_NOSYS, "unbound");
    check(!gfx2_bind_draw(dev,0,&m), "bind");
    struct layer_head *h = dev->head[0].binding.layers;
    h->io = &io;
    gfx2_pal[1] = 0xffffff;
    provider.overlay_fmt = 1u << 1;
    provider.overlay_filter = 1u << 1;
    mask = 0;
    caps(4,1,0);
    check(run(&set.h,1)==OS32_ERR_INVAL, "detached");
    mask = 1;
    caps(4,1,1);
    caps(5,1,1);
    caller.access.app_id++;
    check(run(&set.h,1)==OS32_ERR_BUSY, "screen owner");
    caller.access.app_id--;
    set.f.p[2].gen++;
    check(run(&set.h,1)==OS32_ERR_STALE, "last plane");
    set.f.p[2].gen--;
    plane->flags |= GFX2_SF_KEEP;
    check(run(&set.h,1)==0 && run(&set.h,0)==OS32_ERR_NOSYS, "no transfer");
    dev->fence.failed_upto = plane->last_write = 1;
    check(run(&set.h,0)==OS32_ERR_STALE, "wait before unsupported");
    dev->fence.failed_upto = plane->last_write = 0;
    for (unsigned f=1; f<=5; ++f) for (unsigned k=1; k<=3; ++k) {
        frame(f,k);
        caps(0x10400+16*f+k,f==1 && k==1,1);
        plans = decisions = outputs = 0;
        check(run(&set.h,1)==1 && plans==1 && !outputs && base_live==0, "query");
        plans = decisions = 0;
        check(!run(&set.h,0) && plans==1 && decisions==1 && base_live==1, "single decision");
        check(outputs==4 && scan[0]==1 && !scan[1], "phase");
        kmemset(data,16,sizeof(data));
        check(!layer_present(h,&(GXRect){0,0,1,1}) && scan[0]==1, "snapshot");
        check(run(&off.h,1)==1 && !run(&off.h,0) && base_live==0, "off");
    }
    for (int exit_owner=0; exit_owner<2; ++exit_owner) {
        frame(1,1);
        set.target = (GXRect){0,0,W,H};
        check(!run(&set.h,0), "full overlay");
        unsigned before = allocation_attempts;
        rows = 0;
        if (exit_owner) gfx2_layer_owner_exit(owner);
        else check(!run(&off.h,0), "full off");
        check(!h->overlay && !base_live && allocation_attempts==before && rows==2, "full restore bands");
        for (int i=0; i<SIZE; ++i) check(!scan[i], "full restore pixels");
    }
    frame(1,1);
    set.target.y = 10;
    check(!run(&set.h,0), "band overlay");
    struct gfx2_rect r = {0,9,1,3};
    u8 draw[] = {3,4,5};
    u8 *base = h->bind_ctx;
    check(!transfer(h->bind_ctx,1,&r,draw,1), "write DRAW");
    gfx2_dirty_mark(&dev->head[0].binding,&r);
    check(!gfx2_present_draw(0,0,0,9,1,3) &&
          scan[9*W]==3 && scan[10*W]==1 && scan[11*W]==1, "overlay across band");
    check(base[9*W]==3 && base[10*W]==4 && base[11*W]==5, "band base");
    check(!run(&off.h,0) && scan[9*W]==3 && scan[10*W]==4 && scan[11*W]==5, "band off");
    frame(1,1);
    taking_layer = 1;
    check(!gfx2_sysmem_alloc(plane,owner), "input backing");
    taking_layer = 0;
    kmemcpy(plane->kva,data[0],16);
    check(!run(&set.h,0) && !gfx2_surface_free(plane->sid) && base_live==1, "free input");
    u32 colors[3] = {0,0,0xffffff};
    check(!gfx2_layer_recolor(dev,0,3,colors) && scan[0]==2, "recolor retained image");
    frame(3,1);
    set.target.x = W;
    check(!run(&set.h,0) && !scan[0] && base_live==1, "empty replacement");
    set.target.x = -1;
    dev->heads = 2;
    mask = 3;
    check(!gfx2_bind_draw(dev,1,&m), "second head");
    struct gfx2_binding *second = &dev->head[1].binding;
    h->bind->alias->w = 1;
    check(!run(&set.h,0) && h->current[0].box.w==1, "retain");
    struct overlay_state *retained = h->overlay;
    set.head = off.head = 1;
    check(!run(&set.h,0) && base_live==2 && second->layers->overlay!=retained,
          "two snapshots of same sid");
    check(!run(&off.h,0) && !second->layers->overlay && h->overlay==retained,
          "second head off");
    set.head = off.head = 0;
    kmemset(data,16,sizeof(data));
    check(!gfx2_layer_park(dev) && !h->overlay && !h->current[0].video &&
          base_live==1, "park retains snapshot");
    h->bind->alias->w = W;
    check(!gfx2_layer_unpark(dev) && !second->layers->overlay && scan[0]==2 &&
          h->overlay==retained && h->current[0].video==&retained->image &&
          h->current[0].box.x==0 && h->current[0].box.w==2, "same sid restore");
    gfx2_layer_park_drop();
    check(base_live==1, "park cleared after transfer");
    gfx2_binding_invalidate(second);
    gfx2_binding_release(dev,second);
    dev->heads = mask = 1;
    gfx2_layer_owner_exit(owner+1);
    check(base_live==1, "other owner");
    gfx2_layer_owner_exit(owner);
    check(base_live==0 && !h->overlay, "owner");
    dev->fence.issued = dev->fence.failed_upto = 1;
    check(run(&set.h,0)==OS32_ERR_IO && base_live==0, "transition wait");
    dev->fence.issued = dev->fence.failed_upto = 0;
    check(!run(&set.h,0), "before loss");
    GFX2_VideoUpload upload = {.h={GFX2_EXT_VIDEO_UPLOAD,sizeof(upload)},.f=set.f};
    for (int i=0; i<3; ++i)
        upload.in[i] = (GFX2_VideoInput){(uptr)data[i],0,8,32};
    dev->fence.issued = plane->last_write = 1;
    v2.fence_state = failed_writer;
    check(gfx2_extended_for(&caller,0,dev->gen,&upload.h)==OS32_ERR_IO &&
          run(&set.h,0)==OS32_ERR_IO, "upload loses adapter");
    check(base_live==0 && !h->overlay && plane->state==GFX2_ST_LOST, "loss");
    gfx2_adapter_recovered(dev);
    check(run(&set.h,1)==OS32_ERR_STALE, "lost input after recovery");
    dev->fence.completed = 1;
    frame(1,1);
    h->io = NULL;
    check(!run(&set.h,0), "before invalidate");
    gfx2_binding_invalidate(&dev->head[0].binding);
    check(!base_live, "invalidate");
    passed();
}
