/* GFX_LIB2_D5 §5. Exercise the fullscreen handoff and ordinary child exit. */
#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "os32_gfx2_draw.h"

int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    GX *g;
    GXSurface *draw;
    int rc = gfx2_draw_enter(0, &g);
    if (rc) return rc;
    rc = gfx2_draw_screen(g, &draw);
    if (!rc) rc = gfx2_draw_fill(draw, (GXRect){100, 100, 320, 160}, (GXColor){GX_COLOR_INDEX, 7});
    int w, h;
    unsigned long colors;
    if (!rc) rc = gfx2_draw_screen_info(g, &w, &h, &colors);
    if (!rc) rc = gfx2_draw_fill(draw, (GXRect){w - 16, h - 16, 16, 16}, (GXColor){GX_COLOR_INDEX, 7});
    if (!rc) rc = gfx2_draw_present(g, NULL);
    if (!rc) diag_wait(api, seconds, api->kbd_trygetkey, 27);
    int close_rc = gfx2_draw_close(g);
    return rc ? rc : close_rc;
}
