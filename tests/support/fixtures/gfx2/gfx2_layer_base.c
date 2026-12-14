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
