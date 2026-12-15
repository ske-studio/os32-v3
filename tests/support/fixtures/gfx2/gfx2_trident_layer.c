#define TRI_LAYER_TEST
#include "gfx2_trident_draw.c"

static unsigned hides, shows, moved, loaded, old_calls;
/* DRAW uses the mapped aperture directly. Model the same mapped bytes for
 * cursor writes, independently of the fake's cold-start BAR probe. */
static int cursor_byte(void *ctx, enum trident_space space, u32 off, u8 v)
{
    if (space != TRI_SPACE_LFB) return count_command(ctx, space, off, v);
    trident_aperture[off] = v;
    return 0;
}

static int observe_cursor(void *ctx, enum trident_space space, u32 off, u16 v)
{
    if (space == TRI_SPACE_REGS && off == diag->context->cur_vga_base) {
        if ((u8)v == 0x40) ++moved;
        if ((u8)v == 0x44) ++loaded;
        if (v == 0x4150) {
            if (hides && mode_calls != old_calls) pc98_host_exit(35);
            ++hides;
        }
        if (v == 0xc150) {
            if (!moved || !loaded) pc98_host_exit(35);
            ++shows;
        }
    }
    return trident_fake_io.write16(ctx, space, off, v);
}

static void test_layer(u32 a, u32 display)
{
    struct trident_device *d = diag->context;
    struct trident_io io = *d->io;
    io.write8 = cursor_byte;
    io.write16 = observe_cursor;
    d->io = &io;
    u32 draw;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(30);
    struct layer_head *h = gfx2_active()->head[0].binding.layers;
    struct layer_candidate c = {.visible=1, .kind=1, .x=2, .y=3, .w=3, .h=1,
        .box={2,3,3,1}, .colors=&h->colors};
    if (!h->io || pages_alloc(&c.cursor, 12)) pc98_host_exit(30);
    u32 *p = P2V(c.cursor.pfn << 12);
    p[0] = 0xff000000;
    p[1] = 0xffffffff;
    u32 how, before = chip.operations;
    void *ctx = h->bind_ctx;
    d->settings.sw_cursor = true;
    if (h->io->check(ctx, &c, &how) || how != GFX2_HOW_SW || chip.operations != before)
        pc98_host_exit(31);
    d->settings.sw_cursor = false;
    /* Logical 45/49 tie at 47, DAC expansion 44/48 selects entry 1. */
    struct layer_colors near = {.logical={45,49}, .dac={45,49}, .count=256};
    c.colors = &near;
    p[0] = 0xff00002f;
    p[1] = 0;
    if (h->io->check(ctx, &c, &how) || how != GFX2_HOW_SW) pc98_host_exit(32);
    c.colors = &h->colors;
    p[0] = 0xff000000;
    p[1] = 0xffffffff;
    d->mode.selected.flags |= TRI_MODE_DOUBLESCAN;
    if (h->io->check(ctx, &c, &how) || how != GFX2_HOW_SW) pc98_host_exit(30);
    d->mode.selected.flags &= ~TRI_MODE_DOUBLESCAN;
    c.x = 4096;
    if (h->io->check(ctx, &c, &how) || how != GFX2_HOW_SW) pc98_host_exit(30);
    c.x = 2;
    struct layer_res r = {0};
    typeof(d->cursor) old = d->cursor;
    if (h->io->prepare(ctx, &c, &r, GFX2_MODESET_DL) || chip.operations != before ||
        memcmp(&old, &d->cursor, sizeof(old))) pc98_host_exit(30);
    if (layer_set(h, 1, &c, GFX2_MODESET_DL) || shows != 1 ||
        d->cursor.image[0] != 0xc0 || d->cursor.image[4] != 0x40 ||
        d->cursor.bg == d->cursor.fg || trident_aperture[d->cursor.allocation.off] != 0xc0)
        pc98_host_exit(30);
    if (layer_set(h, 1, &c, GFX2_MODESET_DL) || loaded != 1) pc98_host_exit(30);
    shows = 0;
    struct layer_candidate third = c;
    if (pages_alloc(&third.cursor, 12)) pc98_host_exit(30);
    u32 *q = P2V(third.cursor.pfn << 12);
    q[0] = p[0]; q[1] = p[1]; q[2] = 0xffff0000;
    if (layer_set(h, 1, &third, GFX2_MODESET_DL) || h->current[1].how != GFX2_HOW_SW)
        pc98_host_exit(33);
    if (hides != 1) pc98_host_exit(34);
    if (layer_set(h, 1, &c, GFX2_MODESET_DL) || shows != 1 || hides != 1)
        pc98_host_exit(33);
    pages_free(&third.cursor);
    GFX2_ModeInfo mode;
    old_calls = mode_calls;
    moved = loaded = 0;
    if (gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 1, &mode) ||
        gfx2_mode_set(a, 0, 1, mode.id, display) || hides != 2 || shows != 2 ||
        loaded != 1 || d->cursor.fg != 0xffff) pc98_host_exit(35);
    pc98_host_exit(0);
}
