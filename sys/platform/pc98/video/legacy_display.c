#include "planar_native.h"
#include "../../../hal/gfx/pc98_display.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "pc98.h"
#include "display_restore.h"
#include "splash_raster.h"
#include "kstring.h"

static int initial_page;
static u32 colors[16];

int legacy_supported(struct gfx2_binding *b)
{
    GFX2_ModeInfo mode;
    struct pc98_planar_ctx *ctx = b->screen.ctx;
    return b->ops == &pc98_native_ops && ctx && b->alias &&
           !pc98_native_mode(NULL, 0, 0, b->mode_id - 1, &mode) &&
           mode.w == GFX_WIDTH && b->alias->w == mode.w &&
           mode.h == ctx->height && mode.h == b->alias->h && mode.h == gfx_current_height;
}

static void restore_pages(struct pc98_planar_ctx *ctx, u8 *out)
{
    u32 n = GFX_BPL * ctx->height;
    for (int page = 0; page < 2; ++page) {
        _out(GDC_ACCESS_PAGE, page);
        for (int p = 0; p < GVRAM_PLANES; ++p) {
            if (!page && out) kmemcpy(out + p * n, ctx->saved[p], n);
            kmemcpy(display_planar_plane(p), ctx->saved[p], n);
        }
    }
    pc98_select_origin(0, ctx->height, initial_page);
}

/* Repair the previous damage from scanout, never from unsubmitted RAM. */
static void transfer(const PC98Rect *r, const u8 *pixels, u32 height)
{
    u8 row[GFX_BPL];
    int first = r->x >> 3, end = r->x + r->width - 1, last = end >> 3;
    u8 left = 0xffu >> (r->x & 7), right = 0xffu << (7 - (end & 7));
    for (int p = 0; p < GVRAM_PLANES; ++p) {
        volatile u8 *plane = display_planar_plane(p);
        for (u32 y = r->y; y < r->y + r->height; ++y) {
            u32 off = y * GFX_BPL;
            const u8 *src = row;
            if (pixels) src = pixels + p * height * GFX_BPL + off;
            else {
                _out(GDC_ACCESS_PAGE, gfx_display_page);
                for (int x = first; x <= last; ++x) row[x] = plane[off + x];
                _out(GDC_ACCESS_PAGE, gfx_display_page ^ 1);
            }
            for (int x = first; x <= last; ++x) {
                u8 mask = planar_mask(x, first, last, left, right);
                plane[off + x] = (plane[off + x] & ~mask) | (src[x] & mask);
            }
        }
    }
}

void legacy_stop(void)
{
    pc98_select_origin(0, gfx_current_height, gfx_display_page);
}

int legacy_run(u32 op, const PC98Args *args)
{
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    switch (op) {
    case PC98_BEGIN:
        initial_page = gfx_display_page;
        kmemcpy(colors, gfx2_pal, sizeof(colors));
        restore_pages(ctx, (u8 *)args->begin.pixels);
        break;
    case PC98_PRESENT: {
        PC98Present p = args->present;
        if (!p.count && !p.prev_count) return 0;
        for (u32 i = 0; i < p.prev_count; ++i)
            transfer((const PC98Rect *)p.previous + i, NULL, ctx->height);
        for (u32 i = 0; i < p.count; ++i)
            transfer((const PC98Rect *)p.rects + i, (const u8 *)p.pixels, ctx->height);
        pc98_select_origin(vram_scroll_y, ctx->height, gfx_display_page ^ 1);
        break;
    }
    case PC98_SCROLL:
        pc98_select_origin(args->origin, ctx->height, gfx_display_page);
        break;
    case PC98_RASTER:
        return pc98_raster_play((const PC98Row *)args->raster.rows, args->raster.count, colors);
    case PC98_END:
        restore_pages(ctx, NULL);
        planar_apply_palette(NULL, 0, 16, colors);
        break;
    default:
        return OS32_ERR_INVAL;
    }
    return 0;
}
