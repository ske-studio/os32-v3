/* Check the actual DRAW plan independently of GX execution and readback. */
#include "os32api.h"
#include "os32_gfx2_draw.h"
#include "../lib/rt/diag_wait.h"

#define GFX_STATS_QUERY 0x47585354U

int main(int argc, char **argv, KernelAPI *api)
{
    GX *g;
    GXSurface *screen;
    GFX2_SessionInfo si;
    GFX2_SurfaceDesc desc;
    GFX2_AdapterInfo info = {0};
    u32 sid, fill_how = 0, copy_how = 0;
    int ok = 0, a, n;
    (void)argc; (void)argv;
    if (gfx2_draw_enter(0, &g)) goto report;
    if (diag_index8(g)) goto close;
    n = api->gfx2_adapter_count();
    for (a = 0; a < n; a++)
        if (!api->gfx2_adapter_info(a, &info) && (info.flags & GFX2_AF_ACTIVE)) break;
    if (a >= n || api->gfx2_session_info(a, &si) || si.transfer_fmt != GFX2_FMT_INDEX8 ||
        api->gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &sid) ||
        api->gfx2_surface_desc(sid, &desc) || gfx2_draw_screen(g, &screen)) goto close;
    GFX2_Op fill = {.op=GFX2_OP_FILL, .rop=GFX2_ROP_PATCOPY, .dst=sid, .dw=32, .dh=32, .fg={.v=1}};
    GFX2_Op copy = {.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .dst=sid, .src=sid,
                    .dx=64, .dw=32, .dh=32, .sw=32, .sh=32};
    int f = api->gfx2_check_actual(a, si.adapter_gen, &fill, &fill_how);
    int c = api->gfx2_check_actual(a, si.adapter_gen, &copy, &copy_how);
    u32 overlap_how = 0;
    copy.dx = 16;
    int o = api->gfx2_check_actual(a, si.adapter_gen, &copy, &overlap_how);
    u32 expected = desc.pool == GFX2_POOL_VRAM ? GFX2_HOW_HW : GFX2_HOW_SW;
    GXRect src = {0, 0, 32, 32}, dst = {64, 0, 32, 32};
    u8 pixels[32 * 32];
#ifdef KDEBUG_MEASURE
    GFX_Stats st0, st1;
    int before = api->kdebug_call(GFX_STATS_QUERY, &st0, sizeof(st0));
#endif
    int r1 = gfx2_draw_fill(screen, src, (GXColor){GX_COLOR_INDEX, 1});
    int r2 = gfx2_draw_copy(screen, dst, screen, src, NULL);
    int flush = gfx2_draw_present(g, NULL);
#ifdef KDEBUG_MEASURE
    int after = api->kdebug_call(GFX_STATS_QUERY, &st1, sizeof(st1));
#endif
    int match = !gfx2_draw_get(screen, src, pixels, 32);
    for (int i = 0; match && i < 1024; i++) match = pixels[i] == 1;
    if (gfx2_draw_get(screen, dst, pixels, 32)) match = 0;
    for (int i = 0; match && i < 1024; i++) match = pixels[i] == 1;
    /* A forward copy would repeat the left half over the right half. */
    GXRect overlap = {16, 0, 32, 32};
    int r3 = gfx2_draw_fill(screen, (GXRect){16, 0, 16, 32}, (GXColor){GX_COLOR_INDEX, 2});
    if (!r3) r3 = gfx2_draw_copy(screen, overlap, screen, src, NULL);
    if (!r3) r3 = gfx2_draw_flush(g);
    int moved = !r3 && !gfx2_draw_get(screen, overlap, pixels, 32);
    for (int i = 0; moved && i < 1024; i++) moved = pixels[i] == (i % 32 < 16 ? 1 : 2);
    ok = !f && !c && fill_how == expected && copy_how == expected && !r1 && !r2 && !flush && match;
    ok = ok && !o && overlap_how == expected && moved;
    api->kprintf(0xE1, "backend %s screen %dx%d fmt=%u lease_mask=0x%x first=%u count=%u\n",
                 info.driver, desc.w, desc.h, si.display_fmt, si.lease_mask, si.lease_first, si.lease_count);
    api->kprintf(0xE1, "how fill=%u copy=%u expected=%u GX fill=%d copy=%d flush=%d pixels=%d\n",
                 fill_how, copy_how, expected, r1, r2, flush, match);
    api->kprintf(0xE1, "overlap plan=%d how=%u GX=%d pixels=%d\n", o, overlap_how, r3, moved);
#ifdef KDEBUG_MEASURE
    if (!before && !after)
        api->kprintf(0xE1, "hw_ops %u -> %u present_bytes +%u commits +%u\n", st0.hw_ops, st1.hw_ops,
                     st1.present_bytes - st0.present_bytes, st1.commits - st0.commits);
#endif
close:
    if (gfx2_draw_close(g)) ok = 0;
report:
    api->kprintf(ok ? 0xC1 : 0x41, "%s", "hal_test done\n");
    return ok ? 0 : 1;
}
