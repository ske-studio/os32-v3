#define LAYER_BASE_TEST
#include "gfx2_draw_backing.c"
#include "layer_private.h"

static unsigned registrations, unbinds;
static void register_head(void *p, u32 head, void *ctx, struct layer_head *h)
{
    check(!head && ctx == ram && h->bind_ctx == ctx, "layer context");
    ++registrations;
}
static void unregister_head(void *ctx) { ++unbinds; }
static const struct layer_io io = {.bind=register_head, .unbind=unregister_head};
static int saved(void *ctx, int x, int y, u32 n, void *out) { __builtin_trap(); }

static void zeroed(struct layer_head *h, int packed)
{
    check(h && h->cpp == 1 && h->row && layer_live == 2, "layer row");
    for (unsigned i = 0; i < W*6; ++i) check(!h->row[i], "row zero");
    if (!packed) {
        check(!h->base.n && !base_live, "planar saved");
        return;
    }
    check(h->base_pitch == W && h->base.bytes == SIZE && base_live == 1, "base shape");
    u8 *p = P2V(h->base.pfn * PAGE_SIZE);
    for (unsigned i = 0; i < SIZE; ++i) check(!p[i], "base zero");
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
    if (y == 5) return OS32_ERR_IO;
    kmemcpy(scan + y*W+x, in, n);
    return 0;
}

static void present_pixels(struct gfx2_binding *b)
{
    struct layer_head *h = b->layers;
    u8 *base = P2V(h->base.pfn << 12);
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
          base[W+1]==11 && scan[W+1]==11 && base[3*W+2]==11 &&
          scan[3*W+2]==2 && scan[3*W+3]==11 && !base[3*W], "mixed bands");
    h->current[1].visible = 0;
    check(!layer_repaint(h, &(GXRect){2,3,1,1}) && scan[3*W+2]==11, "repaint base");
#ifdef COMPLETION
    h->current[1].visible = 1;
    base[4*W+2] = scan[4*W+2] = 66;
    gfx2_dirty_mark(b, &(struct gfx2_rect){0,4,2,1});
    gfx2_dirty_mark(b, &(struct gfx2_rect){3,4,2,1});
    check(!gfx2_commit_bound(b, (GXRect){0,4,5,1}) && base[4*W]==11 &&
          base[4*W+2]==66 && scan[4*W+2]==66 && base[4*W+4]==11, "sparse base");
    gfx2_dirty_mark(b, &(struct gfx2_rect){1,4,3,3});
    check(gfx2_commit_bound(b, (GXRect){1,4,3,3})==OS32_ERR_IO &&
          dev->state==GFX2_AD_LOST && !b->dirty[4*W/8] && b->dirty[5*W/8]==0x70 &&
          b->dirty[6*W/8]==0x70 && base[4*W+2]==11 && !base[5*W+2] &&
          scan[4*W+2]==11 && !scan[5*W+2], "completed rows");
    passed();
#endif
}

void _start(void)
{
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
    present_pixels(b);
    b->layers->current[0].visible = 1;
    b->layers->current[1].x = 19;
    b->layers->cursor_owner = 9;
    m.id = 2;
    check(!gfx2_bind_draw(dev, 0, &m) && b->layers->bind == b &&
          b->layers->current[0].visible && b->layers->current[1].x == 19 &&
          b->layers->cursor_owner == 9 && registrations == 2 && unbinds == 1 &&
          base_live == 1 && layer_live == 2, "mode transfer");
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
