#include "gfx_osri_boot.h"
#include "gfx_osri.h"
#include "gfx_osri_key.h"
#include "kernel_tick.h"
#include "platform_splash.h"
#include "../../idle_work.h"
#include "gfx_osri_view.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "../../../hal/gfx/v2/gfx2_int.h"
#include "gfx_hal.h"
#include "config.h"
#include "kmalloc.h"
#include "kprintf.h"
#include "vfs.h"

static bool shown;
static u32 shown_tick;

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
    if (!rc) rc = g_backend->present_rect(x, y, GFX_WIDTH, GFX_HEIGHT);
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
    shown_tick = tick_count;
    shown = true;
    kprintf(0, "[splash] %s shown\n", path);
}

void boot_splash_end(void)
{
    if (!shown) return;
    while (tick_count - shown_tick < PLATFORM_SPLASH_IMAGE_TICKS) {
        if (gfx_osri_key(0, 1) == 0) break;
        idle_wait_step();
    }
    (void)shutdown_display(gfx_is_started());
    shown = false;

    /* Keep typeahead following the last frame's Esc presses. */
    for (;;) {
        int key = input_peekkey();
        if (key < 0 || (key & 0xff) != OSRI_ESC_ASCII) break;
        input_trygetkey();
    }
}
