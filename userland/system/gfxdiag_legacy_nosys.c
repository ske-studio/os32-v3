#include "os32api.h"
#include "pc98_display_abi.h"
#include <string.h>

int gfxdiag_legacy(KernelAPI *api, int step, const char **where, int *height)
{
    (void)step;
    *where = NULL;
    *height = 0;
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
