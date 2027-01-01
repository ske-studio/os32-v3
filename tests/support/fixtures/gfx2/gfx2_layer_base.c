#define LAYER_BASE_TEST
#include "gfx2_draw_backing.c"
#include "layer_private.h"

static unsigned registrations, unbinds;
static struct layer_head *managed;
static void register_head(void *p, u32 head, void *ctx, struct layer_head *h)
{
    check(!head && ctx == ram && h->bind_ctx == ctx, "layer context");
    check(!managed && h->bind == &dev->head[head].binding && h->bind->layers == h,
          "old unbound and new installed");
    managed = h;
    ++registrations;
}
static void unregister_head(void *ctx) { managed = NULL; ++unbinds; }
enum { NORMAL, STOP_FAIL, ROW_FAIL, DISPLAY_FAIL, COLOR_FAIL, COLOR_REJECT };
static unsigned trace, pixels, written, prior;
static int prepare_rc, fault;
static struct layer_head *observed;
static u32 old_pfn;

static int choose(void *ctx, const struct layer_candidate *c, u32 *how)
{
    check(managed && managed == dev->head[0].binding.layers && (trace != 6 || !base_live), "bind before check");
    trace = trace * 10 + 1;
    if (written) {
        check(gfx2_pal[2] == prior && c->colors->logical[2] == written &&
              c->colors->dac[2] == written && c->colors->logical[3] == 99, "pending colors");
        if (fault == COLOR_REJECT) return OS32_ERR_NOSPC;
    }
    *how = GFX2_HOW_HW;
    return 0;
}
static int reserve(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    trace = trace * 10 + 2;
    if (prepare_rc) return prepare_rc;
    if (c->kind) {
        if (observed && observed->current[1].how == GFX2_HOW_HW)
            check(r->device_res == ram && r->issued, "reuse cursor");
        r->device_res = ram;
    } else r->device_res = scan + c->box.x;
    return 0;
}
static int show_layer(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    trace = trace * 10 + 3;
    if (observed) check(observed->current[1].cursor.pfn == old_pfn, "old image through display");
    r->issued = 1;
    return fault == DISPLAY_FAIL ? OS32_ERR_IO : 0;
}
static int hide_layer(void *ctx, struct layer_res *r, u32 dl)
{
    trace = trace * 10 + 4;
    return fault == STOP_FAIL ? OS32_ERR_IO : 0;
}
static void release_layer(void *ctx, struct layer_res *r) { trace = trace * 10 + 5; }
static const struct layer_io io = {register_head, unregister_head, choose, reserve,
                                   show_layer, hide_layer, release_layer};
static int write_color(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    prior = gfx2_pal[first];
    written = rgb[0];
    return 0;
}

static int saved(void *ctx, int x, int y, u32 n, void *out) { __builtin_trap(); }

static void zeroed(struct layer_head *h, int packed)
{
    check(h && h->cpp == 1 && h->row && layer_live == 2, "layer row");
    for (unsigned i = 0; i < W*6; ++i) check(!h->row[i], "row zero");
    check(!base_live && h->row_bytes == 16384, "scratch only");
}

static unsigned bands, lines;
static int band(void *ctx, const struct gfx2_rect *r)
{
    ++bands;
    return transfer(ctx, 0, r, scan + r->y*W+r->x, W);
}

static int line(void *ctx, int x, int y, u32 n, const void *in)
{
    ++lines;
    pixels += n;
    if (observed) {
        check(observed->current[1].cursor.pfn == old_pfn, "old through repaint");
        if (fault == ROW_FAIL || fault == COLOR_FAIL) return OS32_ERR_INVAL;
    }
    if (y == 5) return OS32_ERR_IO;
    kmemcpy(scan + y*W+x, in, n);
    return 0;
}

static void present_pixels(struct gfx2_binding *b)
{
    struct layer_head *h = b->layers;
    ops.present = band;
    ops.front_row = line;
    kmemset(ram, 11, SIZE);
    h->colors.count = 16;
    h->colors.logical[11] = 0x0000ff;
    h->colors.logical[2] = 0x80007f;
    h->colors.logical[3] = 0x80007f;
    h->current[1] = (struct layer_candidate){.visible=1, .how=GFX2_HOW_SW,
        .box={2,3,2,3}, .x=2, .y=3, .w=2, .h=3, .colors=&h->colors,
        .cursor={.pfn=V2P(bases[3])/PAGE_SIZE}};
    bases[3][2] = bases[3][3] = 128;
    gfx2_dirty_mark(b, &(struct gfx2_rect){1,1,4,3});
    check(!gfx2_commit_bound(b, (GXRect){1,1,4,3}) && bands==1 && lines==1 &&
          scan[W+1]==11 && ram[3*W+2]==11 &&
          scan[3*W+2]==2 && scan[3*W+3]==11 && !scan[3*W], "mixed bands");
    h->current[1].visible = 0;
    check(!layer_repaint(h, &(GXRect){2,3,1,1}) && scan[3*W+2]==11, "repaint base");
#ifdef COMPLETION
    h->current[1].visible = 1;
    scan[4*W+2] = 66;
    gfx2_dirty_mark(b, &(struct gfx2_rect){0,4,2,1});
    gfx2_dirty_mark(b, &(struct gfx2_rect){3,4,2,1});
    check(!gfx2_commit_bound(b, (GXRect){0,4,5,1}) && scan[4*W]==11 &&
          scan[4*W+2]==66 && scan[4*W+4]==11, "sparse base");
    gfx2_dirty_mark(b, &(struct gfx2_rect){1,4,3,3});
    check(gfx2_commit_bound(b, (GXRect){1,4,3,3})==OS32_ERR_IO &&
          dev->state==GFX2_AD_LOST && !b->dirty[4*W/8] && b->dirty[5*W/8]==0x70 &&
          b->dirty[6*W/8]==0x70 &&
          scan[4*W+2]==11 && !scan[5*W+2], "completed rows");
    passed();
#endif
}

#ifdef SCENARIO
static struct layer_candidate image_at(int x)
{
    struct layer_candidate c = {.visible=1, .box={x,2,2,1}, .x=x, .y=2, .w=2, .h=1,
                                 .cursor={.owner=LEDGER_OWNER_KERNEL,.n=1,.bytes=8}};
    taking_layer = 1;
    check(pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL,1,0,0,0,&c.cursor.pfn), "cursor page");
    taking_layer = 0;
    u8 *p = P2V(c.cursor.pfn << 12);
    kmemset(p, 0, 8);
    p[2] = p[3] = 255;
    return c;
}

static void changes(struct layer_head *h)
{
    observed = h;
    ops.present = band;
    ops.front_row = line;
    struct layer_candidate old = image_at(2), next = image_at(3), off = {0};
    h->colors.count = 16;
    h->colors.logical[1] = 0xff0000;
    check(!layer_set(h,1,&old,1000000) && trace == 123, "check prepare display");
    old_pfn = old.cursor.pfn;
    fault = SCENARIO;
    trace = pixels = 0;
    if (fault == STOP_FAIL || fault == ROW_FAIL || fault == COLOR_FAIL)
        prepare_rc = OS32_ERR_NOSPC;
    if (fault >= COLOR_FAIL) {
        provider.apply_palette = write_color;
        gfx2_pal[3] = 99;
        u32 value = 0x112233;
        check(gfx2_palette_update(dev,2,1,&value) == OS32_ERR_IO && written &&
              !gfx2_pal[2] && !palette[2].r, "palette failure");
    } else if (fault) {
        check(layer_set(h,1,&next,1000000) == OS32_ERR_IO &&
              (fault != STOP_FAIL || trace == 124), "stop without release");
    } else {
        prepare_rc = OS32_ERR_INVAL;
        check(layer_set(h,1,&next,1000000) == OS32_ERR_INVAL && !pixels &&
              h->current[1].cursor.pfn == old_pfn && trace == 12, "prepare rejection");
        prepare_rc = trace = 0;
        check(!layer_set(h,1,&next,1000000) && trace == 123 && !pixels &&
              h->current[1].x == 3, "hardware cursor move");
        old_pfn = next.cursor.pfn;
        gfx2_pal[3] = 99;
        v2.palette = write_color;
        for (int i = 0; i < 2; ++i) {
            if (i) provider.apply_palette = write_color;
            u32 value = 0x112233 + i;
            trace = 0;
            check(!gfx2_palette_update(dev,2,1,&value) && trace == 123 && !pixels &&
                  gfx2_pal[2] == written && written == value, "palette commit");
        }
        written = trace = 0;
        h->colors.logical[1] = 0xff0000;
        prepare_rc = OS32_ERR_NOSPC;
        check(!layer_reeval(h,1000000) && trace == 1245 && pixels == 2 &&
              h->current[1].how == GFX2_HOW_SW && scan[2*W+3] == 1, "fallback");
        h->io = NULL;
        trace = pixels = 0;
        check(!layer_set(h,1,&old,1000000) && !trace && pixels == 4 &&
              scan[2*W+2] == 1 && !scan[2*W+3], "software only");
        old_pfn = old.cursor.pfn;
        u8 *image = P2V(next.cursor.pfn << 12);
        image[3] = 0;
        image[6] = image[7] = 255;
        next.x = next.box.x = 2;
        pixels = 0;
        check(!layer_set(h,1,&next,1000000) && pixels == 2 &&
              !scan[2*W+2] && scan[2*W+3] == 1, "replace image in same box");
        old_pfn = next.cursor.pfn;
        h->io = &io;
        prepare_rc = trace = pixels = 0;
        check(!layer_set(h,1,&old,1000000) && trace == 123 && pixels == 2 &&
              !scan[2*W+3], "restore software box for hardware cursor");
        old_pfn = old.cursor.pfn;
        trace = pixels = 0;
        check(!layer_set(h,1,&off,1000000) && !pixels && trace == 45, "hide hardware cursor");
        old_pfn = trace = 0;
        struct layer_candidate video = {.visible=1,.box={2,2,2,1}};
        kmemset(ram, 17, SIZE);
        check(!layer_set(h,0,&video,1000000) && trace == 123 &&
              !layer_present(h,&(GXRect){1,1,4,2}) &&
              scan[2*W+1] == 17 && !scan[2*W+2] && !scan[2*W+3] &&
              scan[2*W+4] == 17 && ram[2*W+2] == 17, "video key");
        trace = 0;
        video.box.x++;
        check(!layer_set(h,0,&video,1000000) && trace == 12453, "replace video reservation");
        trace = 0;
        check(!layer_set(h,1,&next,1000000) && trace == 123, "show cursor over video");
        old_pfn = next.cursor.pfn;
        next.x = next.box.x = 3;
        trace = 0;
        check(!layer_set(h,1,&next,1000000) && trace == 123, "move cursor keeps video");
        pgalloc_free_n_owner(old.cursor.owner,old.cursor.pfn,1);
    }
    if (fault) check(dev->state == GFX2_AD_LOST && !h->current[1].cursor.n &&
                     !base_used[0] && base_live == 1, "LOST returns old only");
    pgalloc_free_n_owner(next.cursor.owner,next.cursor.pfn,1);
    check(!base_live, "caller returns candidate");
    passed();
}
#endif

static int apply_mode(void *ctx, u32 head, u32 mask, const GFX2_ModeInfo *m,
                      const struct gfx2_surf *s)
{
    check(trace == 45 && !managed->res[0].issued, "stop and release before apply");
    trace = 6;
    return mode_error;
}

static int power(void *ctx, u32 head, u32 state)
{
    check(!trace, "DPMS before display");
    trace = 7;
    return state ? OS32_ERR_INVAL : 0;
}

void _start(void)
{
    v2.enum_mode = modes_for;
    v2.enum_conn = connector;
    v2.mode_set = apply_mode;
    v2.dpms = power;
    DISPLAY_FALLBACK_BACKEND->native_ops = &ops;
    DISPLAY_FALLBACK_BACKEND->native_release = release_model;
    setup(SIZE);
    dev = gfx2_active();
    dev->v1->layers = &io;
    struct gfx2_binding next, *b = &dev->head[0].binding;
    GFX2_ModeInfo m = {.w=W, .h=H, .id=1, .fmt=GFX2_FMT_INDEX8};
    refuse_base = 1;
    check(gfx2_bind_draw(dev, 0, &m) == OS32_ERR_NOSPC && !ram_binds &&
          !registrations && !layer_live && !base_live, "base failure before bind");
    refuse_base = 0;
    check(!gfx2_bind_prepare(dev, 0, &m, &next), "prepare");
    zeroed(next.layers, 1);
    gfx2_bind_abort(dev, &next);
    check(!base_live && !layer_live && !unbinds, "abort returns base");
    check(!gfx2_bind_draw(dev, 0, &m), "packed bind");
    zeroed(b->layers, 1);
#ifdef SCENARIO
    changes(b->layers);
#endif
    present_pixels(b);
    provider.scan_pool = 0;
    dev->head[0].mode_id = 2;
    scan_id = gfx2_find_alias(0, 0, GFX2_ROLE_DISPLAY)->sid;
    struct layer_candidate video = {.visible=1, .box={2,2,1,1}, .params.target={2,2,3,1}};
    check(!layer_set(managed, 0, &video, 1000000), "initial hardware layer");
    struct layer_head *prev = managed;
    check(scan[W+1] == 11, "confirmed before mode");
    trace = 0;
    refuse_base = 1;
    check(rebind() == OS32_ERR_NOSPC && !trace && managed == prev && scan[W+1] == 11 && managed->res[0].issued,
          "prepare failure keeps display");
    refuse_base = 0;
    mode_error = OS32_ERR_BUSY;
    check(rebind() == OS32_ERR_BUSY && trace == 6123 && managed == prev &&
          managed->res[0].issued && scan[W+1] == 11 && managed->current[0].box.w == 3, "abort then restore original target");
    mode_error = 0;
    trace = 0;
    b->layers->current[1].x = 19;
    b->layers->current[1].box = (GXRect){0};
    b->layers->cursor_owner = 9;
    check(!rebind() && trace == 6123 && managed == b->layers && managed != prev &&
          b->layers->bind == b &&
          b->layers->current[0].visible && b->layers->current[1].box.x == 19 && b->layers->current[1].box.w == 2 &&
          b->layers->cursor_owner == 9 && registrations == 2 && unbinds == 1 &&
          !base_live && layer_live == 2, "mode transfer");
    trace = 0;
    check(gfx2_dpms(0,0,1) == OS32_ERR_INVAL && trace == 7, "DPMS rejection");
    trace = 0;
    check(!gfx2_dpms(0,0,0) && trace == 7123, "DPMS success");
    gfx2_adapter_lost(dev, 1);
    check(!b->layers->current[0].visible && !b->layers->cursor_owner, "lost current");
    gfx2_binding_invalidate(b);
    check(!base_live && !layer_live && unbinds == 1 && !b->layers, "lost returns base");

    ops.base_row = saved;
    m.fmt = 0;
    check(!gfx2_bind_prepare(dev, 0, &m, &next), "planar prepare");
    zeroed(next.layers, 0);
    gfx2_bind_abort(dev, &next);
    check(!layer_live, "planar abort");
    passed();
}
