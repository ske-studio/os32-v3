/* Device-side observations for the common HAL, D1 §5 T/D/P/W. */
enum { WIDTH = 16, HEIGHT = 10 };
static u8 indices[HEIGHT][WIDTH];
static unsigned row_calls, present_calls, fail_present;
static u8 first_input;
static struct gfx2_rect submitted[8];
static int planar_mode(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    if (head || fmt || i) return OS32_ERR_INVAL;
    *out = (GFX2_ModeInfo){.id=1, .w=WIDTH, .h=HEIGHT};
    return 0;
}

static int planar_bind(void *ctx, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    *out = (struct native_screen){.transfer_fmt=GFX2_FMT_INDEX8,
        .draw={.w=m->w, .h=m->h, .pool=GFX2_POOL_SYSMEM}};
    return 0;
}

static int planar_check(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    *how = ex->op->op == GFX2_OP_FILL ? GFX2_HOW_SW : GFX2_HOW_NOSUPPORT;
    return 0;
}

static int planar_fill(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changes)
{
    struct gfx2_rect r = ex->clip;
    for (int y = r.y; y < r.y + r.h; ++y)
        kmemset(&indices[y][r.x], ex->op->fg.v, r.w);
    changes->rect(changes->ctx, &r);
    return 0;
}

static int planar_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    ++row_calls;
    if (write) first_input = *p;
    for (int y = 0; y < r->h; y++)
        for (int x = 0; x < r->w; x++) {
            u8 *pixel = &indices[r->y + y][r->x + x];
            if (write) *pixel = p[y * pitch + x] & 15;
            else p[y * pitch + x] = *pixel;
        }
    return 0;
}

static int planar_present(void *ctx, const struct gfx2_rect *r)
{
    if (present_calls >= 8) __builtin_trap();
    submitted[present_calls++] = *r;
    return present_calls == fail_present ? OS32_ERR_BUSY : 0;
}

static void planar_release(void *ctx) {}

static int rectangle(unsigned i, int x, int y, int w, int h)
{
    struct gfx2_rect r = submitted[i];
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static int pattern_and_overlap(struct gfx2_adapter *a, u32 dst, u32 src)
{
    u8 mono[8] = {0x80};
    u32 colors[64] = {[8]=0x6d, [9]=0x12};
    GFX2_Op pattern[] = {
        {.op=GFX2_OP_SET_PATTERN, .data=(u32)mono, .fg.v=3, .bg.v=5},
        {.op=GFX2_OP_FILL, .dst=src, .dw=2, .dh=1, .rop=GFX2_ROP_PATCOPY, .flags=GFX2_F_PAT},
        {.op=GFX2_OP_SET_PATTERN, .data=(u32)colors, .flags=GFX2_F_PAT_COLOR},
        {.op=GFX2_OP_FILL, .dst=src, .dy=1, .dw=2, .dh=1, .rop=GFX2_ROP_PATCOPY, .flags=GFX2_F_PAT}
    };
    u32 done, fence, how = 99;
    if (gfx2_check_actual(a->index,a->gen,pattern,&how) || how != GFX2_HOW_SW ||
        gfx2_check_actual(a->index,a->gen,pattern+1,&how) != OS32_ERR_INVAL ||
        gfx2_submit(a->index,pattern,4,a->gen,&done,&fence) || done != 4 || fence ||
        gfx2_check_actual(a->index,a->gen,pattern+3,&how) != OS32_ERR_INVAL) return 49;
    u8 read[4] = {0};
    GFX2_Op overlap[] = {
        {.op=GFX2_OP_READBACK, .src=src, .sw=2, .sh=2, .data=(u32)read, .pitch=2},
        {.op=GFX2_OP_HOSTDATA, .dst=dst, .dw=1, .dh=1, .data=(u32)&read[2], .pitch=1,
         .flags=GFX2_F_SRCKEY, .skey={13,13}}
    };
    if (gfx2_submit(a->index,overlap,2,a->gen,&done,&fence) || done != 2 || fence ||
        read[0] != 3 || read[1] != 5 || read[2] != 0x6d || read[3] != 0x12 ||
        indices[0][0] != 13 || first_input != 0x6d || row_calls != 1) return 50;
    present_calls = 0;
    if (fixture_wm->present_draw(a->index,0,0,0,WIDTH,HEIGHT) || present_calls != 1 ||
        !rectangle(0,0,0,1,1)) return 50;
    row_calls = present_calls = 0;
    return 0;
}

static int planar_front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    __builtin_trap();
}

static int planar_submission(void)
{
    static const GfxMode mode = {.width=WIDTH, .height=HEIGHT, .format=GFX_FMT_PLANAR4};
    static const struct native_ops ops = {planar_mode, planar_bind, planar_check,
                                          planar_fill, planar_rows, planar_present, .front_row=planar_front_row};
    v1.modes = &mode;
    v1.mode_count = 1;
    v1.native_ops = &ops;
    v1.native_release = planar_release;
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 43;
    struct gfx2_adapter *a = gfx2_active();
    gfx2_planar_head_mode(a, 1);
    u32 id = a->index, gen = a->gen, sid, src, done, fence;
    if (fixture_wm->screen_surface(id, 0, GFX2_ROLE_DRAW, &sid) ||
        gfx2_surface_create(id, 2, 2, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &src)) return 43;
    GFX2_SurfaceDesc desc;
    if (gfx2_surface_desc(src, &desc)) return 43;
    int rc = pattern_and_overlap(a, sid, src);
    if (rc) return rc;
    /* The pattern left index 18 at (1,1). Its color matches planar index 1. */
    gfx2_pal[0] = 0;
    gfx2_pal[1] = gfx2_pal[18] = 0xffffff;
    GFX2_Op cross = {.op=GFX2_OP_COPY, .src=src, .dst=sid, .sx=1, .sy=1, .sw=1, .sh=1,
                     .dw=1, .dh=1, .rop=GFX2_ROP_SRCCOPY};
    u32 how = 99;
    if (gfx2_check_actual(id, gen, &cross, &how) || how != GFX2_HOW_SW || row_calls ||
        gfx2_submit(id, &cross, 1, gen, &done, &fence) || done != 1 || fence ||
        live_tiles || row_calls != 1 || indices[0][0] != 1 ||
        fixture_wm->present_draw(id,0,0,0,WIDTH,HEIGHT) || present_calls != 1 ||
        !rectangle(0,0,0,1,1)) return 51;
    row_calls = present_calls = 0;
    u8 data[] = {3, 0, 4, 15, 16, 5};
    GFX2_Op batch[] = {
        {.op=GFX2_OP_FILL, .dst=sid, .dx=8, .dw=1, .dh=1, .fg.v=7, .rop=GFX2_ROP_PATCOPY},
        {.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=3, .dh=2, .data=(u32)data, .pitch=3,
         .flags=GFX2_F_SRCKEY, .skey={0,0}}
    };
    if (fixture_wm->submit(id,batch,2,gen,&done,&fence) != OS32_ERR_INVAL ||
        done || fence || row_calls || indices[0][8] ||
        fixture_wm->present_draw(id,0,0,0,WIDTH,HEIGHT) || present_calls) return 44;
    data[3] = data[4] = 0;
    batch[1].pitch = 2;
    if (fixture_wm->submit(id, batch, 2, gen, &done, &fence) != OS32_ERR_INVAL ||
        done || fence || row_calls) return 44;
    batch[1].pitch = 3;
    if (fixture_wm->submit(id,batch,2,gen,&done,&fence) || done != 2 || fence ||
        row_calls != 3 || indices[0][8] != 7 || indices[0][0] != 3 ||
        indices[0][1] || indices[0][2] != 4 || indices[1][2] != 5) return 45;
    fail_present = 2;
    if (fixture_wm->present_draw(id,0,0,0,3,2) != OS32_ERR_BUSY || present_calls != 2 ||
        !rectangle(0,0,0,1,1) || !rectangle(1,2,0,1,1) ||
        fixture_wm->present_draw(id,0,0,0,3,2) || present_calls != 4 ||
        !rectangle(2,2,0,1,1) || !rectangle(3,2,1,1,1) ||
        fixture_wm->present_draw(id,0,0,0,WIDTH,HEIGHT) || present_calls != 5 ||
        !rectangle(4,8,0,1,1)) return 46;

    const u32 window = 1u << 16;
    GXRect rect = {0,0,2,2};
    u8 pixels[] = {6,7,8,16};
    GFX2_Op upload = {.op=GFX2_OP_HOSTDATA, .dst=src, .dw=2, .dh=2,
                      .data=(u32)pixels, .pitch=2};
    if (gfx2_submit(id,&upload,1,gen,&done,&fence) || done != 1 ||
        fixture_wm->bind_window(window,id,gen,src,desc.gen,2,2) ||
        fixture_wm->bind_window(window,id,gen,src,desc.gen,1,2) != OS32_ERR_INVAL ||
        fixture_wm->copy_window(window,rect,3,4) != OS32_ERR_INVAL ||
        fixture_wm->copy_window(window,(GXRect){0,0,0,1},3,4) != OS32_ERR_INVAL ||
        fixture_wm->copy_window(window,rect,WIDTH-1,0) != OS32_ERR_INVAL ||
        fixture_wm->copy_window(window,(GXRect){1,0,2,2},0,0) != OS32_ERR_INVAL ||
        row_calls != 3 || fixture_wm->present_draw(id,0,0,0,WIDTH,HEIGHT) ||
        present_calls != 5) return 47;
    pixels[3] = 9;
    if (gfx2_submit(id,&upload,1,gen,&done,&fence) ||
        fixture_wm->copy_window(window,rect,3,4) || row_calls != 4 ||
        present_calls != 5 || indices[4][3] != 6 || indices[5][4] != 9 ||
        fixture_wm->present_draw(id,0,3,4,2,2) || present_calls != 6 ||
        !rectangle(5,3,4,2,2) || gfx2_surface_free(src) ||
        fixture_wm->copy_window(window,rect,3,4) != OS32_ERR_STALE ||
        fixture_wm->unbind_window(window) || fixture_wm->unbind_window(window)) return 48;
    GFX2_Op full = {.op=GFX2_OP_FILL, .dst=sid, .dw=WIDTH, .dh=HEIGHT,
                    .fg.v=2, .rop=GFX2_ROP_PATCOPY};
    if (fixture_wm->submit(id, &full, 1, gen, &done, &fence) || done != 1 || fence ||
        fixture_wm->present_draw(id, 0, -2, -1, WIDTH+4, HEIGHT+2) ||
        present_calls != 7 || !rectangle(6, 0, 0, WIDTH, HEIGHT) ||
        fixture_wm->present_draw(id, 0, 0, 0, WIDTH, HEIGHT) || present_calls != 7) return 52;
    return 0;
}
