#include "gfx_osri_boot.h"
#include "gfx_osri.h"
#include "gfx_osri_view.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "../../../hal/gfx/v2/gfx2_int.h"
#include "gfx_hal.h"
#include "config.h"
#include "kmalloc.h"
#include "kprintf.h"
#include "vfs.h"

static bool shown;

static int draw_splash(const char *path)
{
    struct gfx_kernel_fb fb;
    if (gfx_kernel_framebuffer(&fb) || fb.format != GFX_BB_PACKED8 ||
        fb.width < GFX_WIDTH || fb.height < GFX_HEIGHT || fb.pitch < fb.width ||
        !g_backend->present_rect) return OS32_ERR_NOSYS;

    struct OsriImage *image = kmalloc(sizeof(*image));
    if (!image) return OS32_ERR_NOSPC;
    int x = ((fb.width - GFX_WIDTH) / 2) & ~3;
    int y = (fb.height - GFX_HEIGHT) / 2;
    fb.planes[0] += y * fb.pitch + x;
    int rc = gfx_osri_bake_pixels(path, &fb, image);
    kfree(image);
    if (!rc) (void)g_backend->present_rect(x, y, GFX_WIDTH, GFX_HEIGHT);
    return rc;
}

void boot_splash_begin(void)
{
    OS32_Stat st;
    const char *path = SYS_SPLASH_USER_IMAGE;
    if (vfs_stat(path, &st)) {
        path = SYS_SPLASH_IMAGE;
        if (vfs_stat(path, &st)) return;
    }

    gfx_init();
    int rc = OS32_ERR_NOSYS;
    if (gfx_is_started()) {
        (void)v1_bridge_begin(GFX2_ROLE_CLIENT, GFX2_CPU_W);
        (void)v1_bridge_begin(GFX2_ROLE_DISPLAY, GFX2_CPU_W);
        rc = draw_splash(path);
        v1_bridge_end(GFX2_ROLE_DISPLAY, GFX2_CPU_W, 0);
        v1_bridge_end(GFX2_ROLE_CLIENT, GFX2_CPU_W, 0);
    }
    if (rc) {
        (void)shutdown_display(gfx_is_started());
        kprintf(0, "[splash] rc=%d: skipped\n", rc);
        return;
    }
    shown = true;
    kprintf(0, "[splash] %s shown\n", path);
}

void boot_splash_end(void)
{
    if (!shown) return;
    (void)shutdown_display(gfx_is_started());
    shown = false;
}
