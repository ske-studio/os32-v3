/* Synchronous OSRI owner. PLANAR4 uses hardware raster, PACKED8 uses normal present. */
#include "gfx_osri_view.h"
#include "osri_view_contract.h"
#include "gfx_osri.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "gfx_hal.h"
#include "../../../hal/gfx/v2/gfx2_int.h"
#include "kmalloc.h"
#include "kstring.h"
#include "gfx_osri_view_internal.h"
#include "kernel_tick.h"
#include "gfx_osri_key.h"
#include "../../idle_work.h"

static u8 nearest_osri(u16 rgb)
{
    int best = 0, distance = 3 * 255 * 255 + 1;
    for (int j = 0; j < 256; ++j) {
        u32 color = gfx2_pal[j];
        int r = (rgb >> 8) * 17 - (int)(color >> 16);
        int g = ((rgb >> 4) & 15) * 17 - (int)((color >> 8) & 255);
        int b = (rgb & 15) * 17 - (int)(color & 255);
        int d = r*r + g*g + b*b;
        if (d < distance) { best = j; distance = d; }
    }
    return best;
}

static void osri_convert(const struct OsriImage *image, const struct gfx_kernel_fb *src,
                         struct gfx_kernel_fb *client)
{
    u8 colors[16];
    unsigned event = 0;
    for (unsigned i = 0; i < 16; ++i) colors[i] = nearest_osri(image->pal[i]);
    for (unsigned y = 0; y < GFX_HEIGHT; ++y) {
        while (event < image->count && image->event[event].line == y) {
            const struct OsriEvent *e = &image->event[event++];
            colors[e->index] = nearest_osri(e->rgb444);
        }
        for (unsigned x = 0; x < GFX_WIDTH; ++x) {
            unsigned off = y * GFX_BPL + x / 8, index = 0;
            for (unsigned p = 0; p < 4; ++p)
                if (src->planes[p][off] & (128u >> (x % 8))) index |= 1u << p;
            client->planes[0][y * client->pitch + x] = colors[index];
        }
    }
}

/* All tick differences are modular. Accumulate them during a long fixed image
 * or repeated extensions rather than treating wraparound as a new deadline. */
static unsigned long long elapsed_us(u32 *previous, unsigned long long elapsed)
{
    u32 now = tick_count;
    elapsed += (unsigned long long)(now - *previous) * (1000000 / OS32_TICK_HZ);
    *previous = now;
    return elapsed;
}

int gfx_osri_bake_pixels(const char *path, struct gfx_kernel_fb *client,
                         struct OsriImage *image)
{
    struct gfx_kernel_fb decoded = { .width = GFX_WIDTH, .height = GFX_HEIGHT,
                                    .pitch = GFX_BPL, .format = GFX_BB_PLANAR4 };
    u8 *pixels = kmalloc(OSRI_PIXELS_BYTES);
    if (!pixels) return OS32_ERR_NOSPC;
    for (unsigned i = 0; i < GFX_BB_PLANES; ++i)
        decoded.planes[i] = pixels + i * GFX_PLANE_SZ;
    int rc = osri_load_checked(path, &decoded, image);
    if (!rc) osri_convert(image, &decoded, client);
    kfree(pixels);
    return rc;
}

static int osri_bake(const char *path, struct gfx_kernel_fb *client,
                     struct OsriImage *image, const struct OsriViewRun *run)
{
    int rc = gfx_osri_bake_pixels(path, client, image);
    if (rc) return rc;

    u32 previous = run->start;
    unsigned long long deadline = image->count ? 1000ULL * run->duration_ms : 0;
    unsigned long long elapsed = elapsed_us(&previous, 0);
    if (image->count && elapsed >= deadline) return OS32_ERR_AGAIN;
    (void)g_backend->present_rect(0, 0, GFX_WIDTH, GFX_HEIGHT);
    elapsed = elapsed_us(&previous, elapsed);
    if (image->count && elapsed >= deadline) return OS32_ERR_AGAIN;
    for (;;) {
        if (gfx_osri_poll_abort(run->caller)) return GFX_OSRI_SHOW_CANCELLED;
        elapsed = elapsed_us(&previous, elapsed);
        for (int i = 0; i < 32; ++i) {
            int key = gfx_osri_key(con_sink_is_enabled(), PLATFORM_OSRI_PEEK);
            if (key < 0) break;
            if (!key) return GFX_OSRI_SHOW_CANCELLED;
            if (key == 1 && image->count) {
                unsigned long long extension = elapsed + GFX_OSRI_SHOW_EXTEND_MS * 1000u;
                if (deadline < extension) deadline = extension;
            }
        }
        if (image->count && elapsed >= deadline) return GFX_OSRI_SHOW_DONE;
        idle_wait_step();
    }
}

int gfx_osri_view(const char *path, u32 duration_ms, int caller)
{
    if (OSRI_VIEW_BUSY(caller))
        return OS32_ERR_BUSY;
    struct gfx_kernel_fb fb;
    if (!g_backend || gfx_kernel_framebuffer(&fb)) return OS32_ERR_NOSYS;
    if (fb.format == GFX_BB_PLANAR4) {
        if (gfx2_planar_bound()) return OS32_ERR_BUSY;
        if (fb.width != GFX_WIDTH || fb.height != GFX_HEIGHT ||
            fb.pitch != GFX_BPL || !g_backend->osri_show) return OS32_ERR_NOSYS;
    } else if (fb.format != GFX_BB_PACKED8 || fb.width < GFX_WIDTH ||
               fb.height < GFX_HEIGHT || fb.pitch < fb.width || !g_backend->present_rect) {
        return OS32_ERR_NOSYS;
    }
    (void)v1_bridge_begin(GFX2_ROLE_CLIENT, GFX2_CPU_W);
    (void)v1_bridge_begin(GFX2_ROLE_DISPLAY, GFX2_CPU_W);
    osri_active = 1;
    struct OsriViewRun run = { .caller = caller, .start = tick_count, .duration_ms = duration_ms };
    struct OsriImage *image = kmalloc(sizeof(*image));
    int rc = OS32_ERR_NOSPC;
    if (fb.format == GFX_BB_PLANAR4) {
        if (image) {
            rc = osri_load_checked(path, &fb, image);
            if (!rc) rc = g_backend->osri_show(image, &run);
        }
        /* Even a partial load overwrites the borrowed BB. */
        for (u32 i = 0; i < GFX_BB_PLANES; i++) kmemset(fb.planes[i], 0, GFX_PLANE_SZ);
        dirty_queue.count = 0;
        prev_dirty.count = 0;
    } else if (image) {
        rc = osri_bake(path, &fb, image, &run);
    }
    if (image) kfree(image);
    v1_bridge_end(GFX2_ROLE_DISPLAY, GFX2_CPU_W, 0);
    v1_bridge_end(GFX2_ROLE_CLIENT, GFX2_CPU_W, 0);
    osri_active = 0;
    return rc;
}
