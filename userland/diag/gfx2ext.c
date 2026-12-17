/* GFX2 D3 §5. Compare DRAW before presenting the small image. */
#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "os32_gfx2_draw.h"
#include "os32_gfx2_ext2d.h"
#include <string.h>

static int raw_rop4(KernelAPI *api, u32 a, u32 gen)
{
    u32 src, dst, done, fence;
    u8 mask = 0x81, got[8];
    if (api->gfx2_surface_create(a, 8, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                 GFX2_USE_RENDER2D, &src)) return 1;
    int rc = api->gfx2_surface_create(a, 8, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                      GFX2_USE_RENDER2D, &dst);
    if (!rc) {
        GFX2_Op ops[] = {
            {.op=GFX2_OP_FILL, .dst=src, .dw=8, .dh=1, .rop=GFX2_ROP_PATCOPY, .fg.v=3},
            {.op=GFX2_OP_FILL, .dst=dst, .dw=8, .dh=1, .rop=GFX2_ROP_PATCOPY, .fg.v=5},
            {.op=GFX2_OP_ROP4, .src=src, .dst=dst, .sw=8, .sh=1, .dw=8, .dh=1,
             .rop=0xaa66, .pitch=1, .data=(u32)&mask},
            {.op=GFX2_OP_READBACK, .src=dst, .sw=8, .sh=1, .pitch=8, .data=(u32)got}
        };
        rc = api->gfx2_submit(a, ops, 4, gen, &done, &fence);
        if (!rc && done != 4) rc = 1;
        for (int i = 0; !rc && i < 8; i++)
            if (got[i] != (i == 0 || i == 7 ? 6 : 5)) rc = 1;
        if (api->gfx2_surface_free(dst)) rc = 1;
    }
    if (api->gfx2_surface_free(src)) rc = 1;
    return rc;
}

static int image(KernelAPI *api, GX *g, int seconds)
{
    GFX2_AdapterInfo info;
    GFX2_SessionInfo session;
    int a, count = api->gfx2_adapter_count();
    for (a = 0; a < count; a++)
        if (!api->gfx2_adapter_info(a, &info) && (info.flags & GFX2_AF_ACTIVE)) break;
    if (a >= count || api->gfx2_session_info(a, &session)) return 2;
    if (raw_rop4(api, a, session.adapter_gen)) return 3;

    GXSurface *src, *draw;
    const GFX2_MaskedRop noop = {
        .h={GFX2_EXT_MASKED_ROP, sizeof(noop)}, .planemask=0,
        .op={.op=GFX2_OP_FILL, .rop=GFX2_ROP_PATCOPY, .dw=32, .dh=16}
    };
    /* Keep the test image below the 64 rows reserved by PowerMac of_fb. */
    GXRect r = {0, 0, 32, 16}, area = {16, 80, 32, 16};
    u8 pixels[16][32], got[16][32];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 32; x++)
            pixels[y][x] = ((x ^ y) & 4) ? 15 : 1;
    if (session.transfer_fmt != GFX2_FMT_INDEX8 ||
        gfx2_draw_screen(g, &draw) ||
        gfx2_draw_create(g, 32, 16, GFX2_FMT_INDEX8, GX_USAGE_CPU, &src) ||
        gfx2_draw_put(src, r, pixels, 32) ||
        gfx2_draw_fill(src, (GXRect){0, 0, 32, 1}, (GXColor){GX_COLOR_INDEX, 7}) ||
        gfx2_draw_extended(g, src, NULL, NULL, &noop.h) ||
        gfx2_draw_get(src, r, got, 32)) return 4;
    memset(pixels[0], 7, 32);
    if (memcmp(got, pixels, sizeof(got))) return 4;
    const GFX2_MaskedRop stripe = {
        .h={GFX2_EXT_MASKED_ROP, sizeof(stripe)}, .planemask=3,
        .op={.op=GFX2_OP_FILL, .rop=GFX2_ROP_PATCOPY, .dy=4, .dw=32, .dh=4, .fg.v=2}
    };
    const GFX2_Composite clear = {
        .h={GFX2_EXT_COMPOSITE, sizeof(clear)}, .rule=GFX2_RULE_CLEAR,
        .src_kind=GFX2_SRC_SOLID, .dx=12, .dy=2, .w=8, .hgt=12
    };
    if (gfx2_draw_extended(g, src, NULL, NULL, &stripe.h) ||
        gfx2_draw_get(src, r, got, 32)) return 7;
    for (int y = 4; y < 8; ++y)
        for (int x = 0; x < 32; ++x) pixels[y][x] = (pixels[y][x] & ~3) | 2;
    if (memcmp(got, pixels, sizeof(got)) ||
        gfx2_draw_extended(g, src, NULL, NULL, &clear.h) ||
        gfx2_draw_get(src, r, got, 32)) return 7;
    if (gfx2_draw_fill(src, (GXRect){12,2,8,12}, (GXColor){GX_COLOR_ARGB, 0xff000000u}) ||
        gfx2_draw_get(src, r, pixels, 32)) return 7;
    /* PLANAR4 supports COPY only within DRAW. Transfer the checked image. */
    if (memcmp(got, pixels, sizeof(got)) || gfx2_draw_put(draw, area, got, 32)) return 4;
    memset(got, 0, sizeof(got));
    if (gfx2_draw_get(draw, area, got, 32) ||
        memcmp(got, pixels, sizeof(got))) return 4;
    if (gfx2_draw_present(g, &area)) return 5;
    diag_wait_key(api, seconds);
    return 0;
}

int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    GX *g;
    int rc = gfx2_draw_enter(0, &g);
    if (!rc) {
        api->kprintf(ATTR_WHITE, "gfx2ext cursor_show rc=%d\n", gfx2_draw_cursor_show(g, 0, 0));
        rc = image(api, g, seconds);
        if (gfx2_draw_close(g) && !rc) rc = 6;
    }
    const char *message = rc ? "gfx2ext FAIL\n" : "gfx2ext OK\n";
    while (*message) api->shell_putchar(*message++, ATTR_WHITE);
    return rc;
}
