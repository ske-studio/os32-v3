#define TRI_LAYER_TEST
#include "gfx2_trident_draw.c"

#include "../fail.h"
static u16 cr[32];
static unsigned ncr, ndac;
static unsigned hides, shows, moved, loaded, old_calls;
/* DRAW uses the mapped aperture directly. Model the same mapped bytes for
 * cursor writes, independently of the fake's cold-start BAR probe. */
static int cursor_byte(void *ctx, enum trident_space space, u32 off, u8 v)
{
    if (space == TRI_SPACE_REGS && off == TRI_EXT_DAC_DATA) ++ndac;
    if (space != TRI_SPACE_LFB) return count_command(ctx, space, off, v);
    trident_aperture[off] = v;
    return 0;
}

static int observe_cursor(void *ctx, enum trident_space space, u32 off, u16 v)
{
    if (space == TRI_SPACE_REGS && off == diag->context->cur_vga_base) {
        if (ncr < 32) cr[ncr++] = v;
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

static void test_video(u32 a, struct layer_head *h, struct trident_device *d)
{
    static const u8 start[] = {0x8f,0x86,0x87,0x88,0x89,0x8a,0x8b,0x8c,0x8d,
        0x90,0x91,0x92,0x93,0x94,0x80,0x81,0x82,0x83,0x95,0x96,0x8e};
    struct gfx2_adapter *dev = gfx2_active();
    GFX2_VideoOverlaySet set = {.h={GFX2_EXT_OVERLAY_SET,sizeof(set)},
        .f={.fmt=GFX2_VIDEO_FMT_YUY2,.w=10,.h=2},.src={0,0,10,2},
        .target={12,8,20,4},.filter=GFX2_VIDEO_FILTER_NEAREST};
    GFX2_VideoOverlayOff off = {.h={GFX2_EXT_OVERLAY_OFF,sizeof(off)}};
    u32 sid[2], base = 0;
    for (u32 i=0; i<2; ++i) {
        FAIL_IF(gfx2_surface_create(a,5,2,GFX2_FMT_XRGB8888,GFX2_POOL_SYSMEM,
                                    GFX2_USE_RENDER2D,&sid[i]), "video surface");
        struct gfx2_surf *s = &gfx2_surfs[sid[i] % GFX2_MAX_SURFACES];
        set.f.p[0] = (GFX2_VideoRef){sid[i],s->gen};
        for (u32 y=0; y<2; ++y)
            kmemset((u8 *)s->kva+y*s->pitch, 40+i*2+y, 20);
        ncr = ndac = 0;
        FAIL_IF(send_overlay(dev,&set.h) || h->current[0].how != GFX2_HOW_HW, "video SET");
        if (!i) base = d->video.allocation.off;
        u32 pos = base + (1-i)*64;
        for (u32 y=0; y<2; ++y)
            FAIL_IF(memcmp(trident_aperture+pos+y*32,(u8 *)s->kva+y*s->pitch,20), "back face");
        if (!i) {
            FAIL_IF(ncr != sizeof(start) || cr[0]!=0x108f || cr[9]!=0x2090 ||
                    cr[10]!=0x91 || cr[20]!=0x948e || d->video.color_key, "video setup");
            FAIL_IF(!ndac || chip.ext_dac[0x57]!=0xc0 || chip.ext_dac[0]!=0x95 ||
                    chip.ext_dac[0x50] || chip.ext_dac[0x54]!=0xff ||
                    chip.ext_dac[0x55] || chip.ext_dac[0x56], "video DAC");
            for (u32 j=0; j<ncr; ++j) FAIL_IF((u8)cr[j]!=start[j], "video sequence");
        } else FAIL_IF(ndac || ncr!=3, "video address only");
        u16 *addr = cr + (i ? 0 : 11);
        for (u32 j=0; j<3; ++j)
            FAIL_IF(addr[j] != (0x92+j+(((pos >> (3+8*j)) & 255)<<8)), "video address");
    }
    ncr = ndac = 0;
    FAIL_IF(send_overlay(dev,&off.h) || !ndac || ncr || d->video.color_key != 16 ||
            d->video.allocation.allocated || d->video.layer_sync, "video OFF");
    u32 end = d->vram.area2d_end, bytes = d->vram.usable_bytes;
    d->vram.area2d_end = d->vram.usable_bytes = d->vram.first_off + 64;
    set.check = 1;
    FAIL_IF(send_overlay(dev,&set.h)!=GFX2_HOW_SW, "video capacity");
    d->vram.area2d_end = end;
    d->vram.usable_bytes = bytes;
    static const struct { u32 w; GXRect target; bool hw; } line[] = {
        {384, {0,0,384,2}, true}, {386, {0,0,386,2}, false},
        {384, {0,0,382,2}, false}, {384, {0,0,384,1}, false},
    };
    for (u32 i=0; i<4; ++i) {
        u32 w = line[i].w;
        struct gfx2_surf f = {.kva=(u8 *)trident_aperture,.pitch=2*w};
        struct layer_candidate c = {.w=w,.h=2,.frame={&f},.params={
            .fmt=GFX2_VIDEO_FMT_YUY2,.filter=GFX2_VIDEO_FILTER_NEAREST,
            .src={0,0,w,2},.target=line[i].target}};
        u32 how;
        FAIL_IF(tri_layer_check(d,&c,&how) ||
                how != (line[i].hw ? GFX2_HOW_HW : GFX2_HOW_SW), "video line");
    }
    FAIL_IF(gfx2_surface_free(sid[0]) || gfx2_surface_free(sid[1]), "video free");
}

static void test_layer(u32 a, u32 display)
{
    struct trident_device *d = diag->context;
    struct trident_io io = *d->io;
    io.write8 = cursor_byte;
    io.write16 = observe_cursor;
    d->io = &io;
    u32 draw;
    FAIL_IF(gfx2_mode_count(a, 0, GFX2_FMT_INDEX8) != (TRI_RAW_CURSOR ? 3 : 6) ||
            gfx2_mode_count(a, 0, GFX2_FMT_RGB565) != (TRI_RAW_CURSOR ? 3 : 5) ||
            gfx2_mode_count(a, 0, GFX2_FMT_XRGB8888) != (TRI_RAW_CURSOR ? 3 : 4),
            "Trident mode band");
    if (TRI_RAW_CURSOR) {
        u32 sid;
        if (gfx2_surface_create(a, 2, 1, GFX2_FMT_ARGB8888, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &sid)) pc98_host_exit(37);
        u32 *pixels = (u32 *)gfx2_surfs[sid % GFX2_MAX_SURFACES].kva;
        pixels[0] = 0xff000000;
        pixels[1] = 0xffffffff;
        const struct GfxCursorImage image = {
            .argb_pm=pixels, .bytes=8, .pitch=8, .width=2, .height=1,
        };
        if (gfx_backend_trident.cursor_image(0, &image) || gfx2_cursor_move(a, 0, 2, 3) ||
            gfx2_cursor_show(a, 0, 1) || shows != 1) pc98_host_exit(37);
        old_calls = mode_calls;
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) ||
            mode_calls != old_calls || hides != 1 || shows != 1) pc98_host_exit(36);
        hides = shows = 0;
        if (gfx2_cursor_show(a, 0, 0) || gfx2_cursor_show(a, 0, 1) != OS32_ERR_INVAL ||
            gfx2_cursor_image(a, 0, sid) || shows || gfx2_cursor_show(a, 0, 1) ||
            shows != 1 || hides || gfx2_cursor_show(a, 0, 0) || hides != 1)
            pc98_host_exit(38);
        pc98_host_exit(0);
    }
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(30);
    hides = 0;
    struct layer_head *h = gfx2_active()->head[0].binding.layers;
    test_video(a, h, d);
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
    FAIL_IF(chip.ext_dac[0x50]!=0x3e || chip.ext_dac[0x51]!=8 || chip.ext_dac[0x55]!=0xff, "mode key");
    old_calls = mode_calls;
    FAIL_IF(gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 3, &mode) ||
            mode.w != 800 || mode.h != 600 ||
            gfx2_mode_set(a, 0, 1, mode.id, display), "Trident SVGA");
    /* Capacity only. A 720-wide input is outside the video engine limit. */
    struct tri_vram_block face = {0};
    u32 bytes = 720 * 480 * 2;
    FAIL_IF(tri_vram_alloc(d, &face, TRI_VRAM_VIDEO, 2 * bytes, 0) != TRI_E_CAP_TOO_SMALL ||
            tri_vram_alloc(d, &face, TRI_VRAM_VIDEO, bytes, 0) ||
            tri_vram_free(d, &face), "Trident SVGA faces");
    pc98_host_exit(0);
}
