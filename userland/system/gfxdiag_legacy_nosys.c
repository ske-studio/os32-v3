#include "os32api.h"
#include "os32_gfx2_draw.h"
#include "pc98_display_abi.h"
#include <string.h>

static int check_unsupported(KernelAPI *api)
{
    enum { HEIGHT = 400 };
    static unsigned char pixels[PC98_DISPLAY_ROW_BYTES * HEIGHT];
    memset(pixels, 0xa5, sizeof(pixels));
    PC98Begin b = {(u32)pixels, sizeof(pixels), PC98_DISPLAY_WIDTH, HEIGHT};
    int rc = api->pc98_display(PC98_BEGIN, 0, (u32)&b, sizeof(b));
    if (rc != OS32_ERR_NOSYS) return rc ? rc : 1;
    for (unsigned i = 0; i < sizeof(pixels); i++)
        if (pixels[i] != 0xa5) return 1;
    return rc;
}

int gfxdiag_legacy(KernelAPI *api, int step, int seconds, const char **where, int *height)
{
    (void)step;
    (void)seconds;
    *where = "enter";
    *height = 0;
    GX *g;
    int rc = gfx2_draw_enter(GFX2_ENTER_BUILTIN | 2, &g);
    if (rc) return rc;
    *where = NULL;
    rc = check_unsupported(api);
    int close_rc = gfx2_draw_close(g);
    if (close_rc) *where = "close";
    return close_rc ? close_rc : rc;
}
