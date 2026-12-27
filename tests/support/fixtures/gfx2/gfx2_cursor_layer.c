#define LAYER_BASE_TEST
#include "gfx2_draw_backing.c"
#include "layer_private.h"

void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }
static unsigned images, moves, shows_cursor;
static int image(void *ctx, u32 head, const struct gfx2_surf *s) { ++images; return 0; }
static int move(void *ctx, u32 head, i32 x, i32 y) { ++moves; return 0; }
static int visible(void *ctx, u32 head, u32 show) { ++shows_cursor; return 0; }

static int front(void *ctx, int x, int y, u32 n, const void *in)
{
    kmemcpy(scan + y*W+x, in, n);
    return 0;
}

static int install(u32 id)
{
    taking_layer = 1;
    int rc = gfx2_cursor_image(0, 0, id);
    taking_layer = 0;
    return rc;
}

static u32 upload(u32 w, u32 h)
{
    u32 id;
    static u8 pixel[65][4] = {{0,0,128,128}};
    check(!gfx2_surface_create(0,w,h,GFX2_FMT_ARGB8888,GFX2_POOL_SYSMEM,
                               GFX2_USE_RENDER2D,&id), "ARGB create");
    check(!issue((GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=id,.dw=w,.dh=h,
                           .pitch=4*w,.data=(u32)pixel}), "ARGB PUT");
    return id;
}

static int present_cursor(void *ctx, const struct gfx2_rect *r)
{
    return transfer(ctx, 0, r, scan + r->y*W + r->x, W);
}

void _start(void)
{
    DISPLAY_FALLBACK_BACKEND->native_ops = &ops;
    DISPLAY_FALLBACK_BACKEND->native_release = release_model;
    ops.front_row = front;
    ops.present = present_cursor;
    v2.check = capable;
    check_error = OS32_ERR_NOSYS;
    v2.cursor_image = image;
    v2.cursor_move = move;
    v2.cursor_show = visible;
    setup(SIZE);
    dev = gfx2_active();
    dev->caps = (GFX2_Caps){.max_w=W,.max_h=128,.max_pitch=W,.pitch_align=4,
        .offset_align=4,.cursor_w=1,.cursor_h=64,.fmt_surface=1u<<GFX2_FMT_INDEX8};
    GFX2_Caps c;
    check(!gfx2_caps(0,&c,sizeof(c)) && c.cursor_w==64 && c.cursor_h==64 &&
          c.cursor_fmt==(1u<<GFX2_FMT_ARGB8888) && dev->caps.cursor_w==1, "public caps");
    u32 id = upload(1,64);
    check(!install(id) && !gfx2_cursor_move(0,0,1,2) && !gfx2_cursor_show(0,0,1) &&
          images==1 && moves==1 && shows_cursor==1 && !base_live, "unbound delegation");
    GFX2_ModeInfo m = {.w=W,.h=H,.id=1,.fmt=GFX2_FMT_INDEX8};
    check(!gfx2_bind_draw(dev,0,&m), "bind");
    struct layer_head *h = dev->head[0].binding.layers;
    h->colors.count = 16;
    h->colors.logical[1] = h->colors.logical[11] = 0x0000ff;
    h->colors.logical[2] = 0x80007f;
    kmemset(h->bind_ctx,11,SIZE);
    kmemset(scan,11,SIZE);
    check(gfx2_cursor_show(0,0,1)==OS32_ERR_INVAL && !gfx2_cursor_show(0,0,0), "empty");
    struct gfx2_surf *s = &gfx2_surfs[id & (GFX2_MAX_SURFACES-1)];
    u32 who = s->owner;
    owner = APP_ID_MIN;
    check(install(0)==OS32_ERR_BUSY, "no grant");
    owner = APP_ID_SHELL;
    dev->state = GFX2_AD_LOST;
    check(install(0)==OS32_ERR_IO, "lost entry");
    dev->state = GFX2_AD_OK;
    s->fmt = GFX2_FMT_INDEX8;
    check(install(id)==OS32_ERR_INVAL, "format");
    s->fmt = GFX2_FMT_ARGB8888;
    check(!install(id) && h->cursor_owner==who && !gfx2_surface_free(id) &&
          install(id)==OS32_ERR_STALE, "private image");
    kmemset(scratch,0,256);
    check(!gfx2_cursor_show(0,0,1) && scan[0]==2 && scan[W]==11, "PM and transparent");
    ((u8 *)h->bind_ctx)[0] = 9;
    gfx2_dirty_mark(h->bind, &(struct gfx2_rect){0,0,1,1});
    rows = 0;
    check(!gfx2_cursor_move(0,0,W-1,H-1) && scan[SIZE-1]==2 && scan[0]==9 && rows==2, "edge");
    check(!gfx2_present_draw(0,0,0,0,1,1) && scan[0]==9 && scan[SIZE-1]==2, "pending DRAW");
    ((u8 *)h->bind_ctx)[0] = 11;
    check(!gfx2_cursor_move(0,0,2147483647,0) && !h->current[1].box.w &&
          scan[SIZE-1]==11 && !gfx2_cursor_move(0,0,(-2147483647-1),0) &&
          !gfx2_cursor_move(0,0,3,1) && scan[W+3]==2, "outside and back");
    id = upload(65,1);
    check(install(id)==OS32_ERR_INVAL && !gfx2_surface_free(id), "width");
    id = upload(64,1);
    s = &gfx2_surfs[id & (GFX2_MAX_SURFACES-1)];
    u8 *pixels = s->kva;
    s->kva = NULL;
    check(install(id)==OS32_ERR_INVAL && scan[W+3]==2 && h->current[1].w==1, "unmapped");
    s->kva = pixels;
    s->kva[254] = 1;
    check(install(id)==OS32_ERR_INVAL && scan[W+3]==2 && h->current[1].w==1, "last PM");
    s->kva[254] = s->kva[255] = 128;
    check(!install(id) && scan[W+66]==2 && base_live==1 && !gfx2_surface_free(id), "replace");
    check(!gfx2_cursor_move(0,0,-63,0) && scan[0]==2 && !gfx2_cursor_show(0,0,0) &&
          scan[0]==11 && !gfx2_cursor_show(0,0,1) && scan[0]==2, "clip hide show");
    check(images==1 && moves==1 && shows_cursor==2, "bound routing"); /* + the first bind hides it */
    passed();
}
