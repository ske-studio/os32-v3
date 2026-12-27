#include "planar_native.h"
#include "../../../hal/gfx/v2/layer_private.h"
#include "kdebug_measure.h"
#include "gfx_hal.h"
#include "pc98.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "display_restore.h"
#include "kstring.h"

static void unpack(u8 **planes, int x, int y, u32 n, void *out)
{
    u8 *dst = out;
    for (u32 i = 0; i < n; ++i) {
        int off = y * GFX_BPL + ((x + i) >> 3);
        u8 mask = 0x80 >> ((x + i) & 7);
        u8 index = 0;
        for (int p = 0; p < GVRAM_PLANES; ++p)
            if (planes[p][off] & mask) index |= 1 << p;
        dst[i] = index;
    }
}

int pc98_base_row(void *ptr, int x, int y, u32 n, void *out)
{
    struct pc98_planar_ctx *ctx = ptr;
    unpack(ctx->saved, x, y, n, out);
    return 0;
}

// HAL expands both ends to complete bytes.
static void store_row(int x, int y, u32 n, const void *in)
{
    const u8 *src = in;
    int off = y * GFX_BPL + (x >> 3);
    for (int p = 0; p < GVRAM_PLANES; ++p) {
        volatile u8 *front = display_planar_plane(p);
        for (u32 i = 0; i < n; i += 8) {
            u8 bits = 0;
            for (int j = 0; j < 8; ++j)
                bits = (bits << 1) | ((src[i + j] >> p) & 1);
            front[off + i / 8] = bits;
        }
    }
}

int pc98_front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    _out(GDC_ACCESS_PAGE, gfx_display_page);
    store_row(x, y, n, in);
    _out(GDC_ACCESS_PAGE, gfx_display_page ^ 1);
    return 0;
}

static void compose_row(struct layer_head *h, u8 **planes, int x, int y, u32 n)
{
    unpack(planes, x, y, n, h->row);
    layer_compose_row(h, x, y, n, h->row);
    store_row(x, y, n, h->row);
}

int pc98_native_present(void *ptr, const struct gfx2_rect *r)
{
    struct pc98_planar_ctx *ctx = ptr;
    struct layer_head *h = gfx2_active()->head[0].binding.layers;
    if (r->x == 0 && r->y == 0 && r->w == GFX_WIDTH && r->h == ctx->height) {
        u32 bytes = GFX_BPL * ctx->height;
        for (int p = 0; p < GVRAM_PLANES; p++)
            kmemcpy(display_planar_plane(p), ctx->draw[p], bytes);
        KDEBUG_ACCOUNT(gfx_counters.present_bytes += bytes * GVRAM_PLANES);
        for (int y = 0; y < ctx->height; ++y)
            if (layer_rows_hit(h, y, y + 1))
                compose_row(h, ctx->draw, 0, y, GFX_WIDTH);
        gfx_vsync_wait();
        gfx_display_page ^= 1;
        display_flip_pages(gfx_display_page, gfx_display_page ^ 1);
        for (int p = 0; p < GVRAM_PLANES; p++)
            kmemcpy(ctx->saved[p], ctx->draw[p], bytes);
        return 0;
    }

    int first = r->x >> 3;
    int last_x = r->x + r->w - 1;
    int last = last_x >> 3;
    u8 left_mask = 0xffu >> (r->x & 7);
    u8 right_mask = 0xffu << (7 - (last_x & 7));
    _out(GDC_ACCESS_PAGE, gfx_display_page);
    for (int y = r->y; y < r->y + r->h; y++) {
        int hit = layer_rows_hit(h, y, y + 1);
        for (int p = 0; p < GVRAM_PLANES; p++) {
            volatile u8 *front = display_planar_plane(p);
            for (int x = first; x <= last; x++) {
                u8 mask = planar_mask(x, first, last, left_mask, right_mask);
                int off = y * GFX_BPL + x;
                u8 value = (ctx->saved[p][off] & ~mask) | (ctx->draw[p][off] & mask);
                if (!hit) front[off] = value;
                ctx->saved[p][off] = value;
            }
        }
        // saved now contains DRAW inside the mask and the previous base outside.
        if (hit) compose_row(h, ctx->saved, first * 8, y, (last - first + 1) * 8);
    }
    KDEBUG_ACCOUNT(gfx_counters.present_bytes += (last - first + 1) * r->h * GVRAM_PLANES);
    _out(GDC_ACCESS_PAGE, gfx_display_page ^ 1);
    return 0;
}

int pc98_native_origin(void *ctx, int row)
{
    struct pc98_planar_ctx *screen = ctx;
    pc98_select_origin(row < 0 ? 0 : row, screen->height, gfx_display_page);
    return GFX2_HOW_HW;
}
