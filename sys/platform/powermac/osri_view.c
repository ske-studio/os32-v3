#include "gfx_hal.h"
#include "osri_view_contract.h"
#include "sys/kern/gfx/osri/gfx_osri.h"
#include "sys/kern/gfx/osri/gfx_osri_view_internal.h"
#include "sys/dev/video/of_fb/backend_of_fb.h"
#include "kmalloc.h"

#include "kernel_tick.h"
#include "sys/kern/gfx/osri/gfx_osri_key.h"
static const struct gfx_kernel_fb *published;
static unsigned long long generation;

const struct gfx_kernel_fb *pm_osri_decoded(unsigned long long *bound)
{
    *bound = generation;
    return osri_active ? published : 0;
}

int gfx_osri_view(const char *path, u32 duration_ms, int caller)
{
    struct gfx_kernel_fb client;
    if (OSRI_VIEW_BUSY(caller)) return OS32_ERR_BUSY;
    if (!g_backend || !g_backend->osri_show || gfx_kernel_framebuffer(&client) ||
        client.format != GFX_BB_PACKED8 || client.width < GFX_WIDTH ||
        client.height < GFX_HEIGHT || client.pitch < client.width ||
        !(generation = of_fb_osri_generation())) return OS32_ERR_NOSYS;

    osri_active = 1;
    struct OsriViewRun run = {caller, tick_count, duration_ms};
    struct gfx_kernel_fb decoded = { .width = GFX_WIDTH, .height = GFX_HEIGHT,
                                    .pitch = GFX_BPL, .format = GFX_BB_PLANAR4 };
    struct OsriImage *image = kmalloc(sizeof(*image));
    u8 *pixels = kmalloc(OSRI_PIXELS_BYTES);
    int rc = OS32_ERR_NOSPC;
    if (pixels && image) {
        for (unsigned i = 0; i < GFX_BB_PLANES; ++i)
            decoded.planes[i] = pixels + i * GFX_PLANE_SZ;
        rc = osri_load_checked(path, &decoded, image);
        if (generation != of_fb_osri_generation()) rc = OS32_ERR_IO;
        if (!rc) {
            published = &decoded;
            rc = g_backend->osri_show(image, &run);
            published = 0;
        }
    }
    if (pixels) kfree(pixels);
    if (image) kfree(image);
    osri_active = 0;
    return rc;
}


int pm_osri_key(void)
{
    return gfx_osri_key(con_sink_is_enabled(), 0);
}
