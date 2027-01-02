#include "trident_draw.h"
#include "sys/hal/gfx/v2/layer_private.h"
#include "lib/gfx2_pixel.h"
#include "paging.h"

static void bind(void *provider, u32 head, void *ctx, struct layer_head *h)
{
    ((struct tri_draw *)ctx)->layers = h;
}

static void unbind(void *ctx)
{
    ((struct tri_draw *)ctx)->layers = NULL;
}

static struct GfxCursorImage image(const struct layer_candidate *c)
{
    return (struct GfxCursorImage){.argb_pm=P2V(c->cursor.pfn << 12),
        .bytes=c->cursor.bytes, .pitch=c->w * sizeof(u32), .width=c->w, .height=c->h};
}

/* Only reuse an issued image. A rejected candidate may free its pages. */
static bool same_cursor(const struct tri_draw *draw, const struct layer_candidate *c)
{
    const struct layer_head *h = draw->layers;
    return h && h->res[1].issued && h->current[1].cursor.pfn == c->cursor.pfn &&
           draw->cursor_mode == draw->device->mode.generation &&
           draw->cursor_colors == c->colors->generation;
}

static int check(void *ctx, const struct layer_candidate *c, u32 *how)
{
    struct trident_device *d = ((struct tri_draw *)ctx)->device;
    if (!c->kind) return tri_layer_check(d, c, how);
    const struct tri_mode *m = &d->mode.selected;
    *how = GFX2_HOW_SW;
    if (c->kind != 1 || !c->cursor.n || !tri_cursor_supported(d) ||
        (m->flags & TRI_MODE_DOUBLESCAN) || c->x < -255 || c->y < -255 ||
        c->x > 4095 || c->y > 4095 ||
        (m->bpp != 8 && !(m->bpp == 16 && m->depth == 16) && m->bpp != 32))
        return 0;
    if (same_cursor(ctx, c)) {
        *how = GFX2_HOW_HW;
        return 0;
    }
    struct GfxCursorImage im = image(c);
    struct tri_cursor_pair pair;
    if (tri_cursor_pixels(&im, NULL, c->colors->dac, m->bpp, m->depth, &pair))
        return 0;
    if (m->bpp == 8) {
        for (u32 i = 0; i < pair.count; ++i)
            if (pair.pixel[i] != gfx2_px_quantize(pair.rgb[i], c->colors->logical, 256))
                return 0;
    }
    *how = GFX2_HOW_HW;
    return 0;
}

static int prepare(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    if (!c->kind) return tri_layer_prepare(((struct tri_draw *)ctx)->device, c, r);
    u32 how;
    check(ctx, c, &how);
    return how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

static int display(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    struct tri_draw *draw = ctx;
    struct trident_device *d = draw->device;
    if (!c->kind) return tri_layer_display(d, c, r);
    if (r->issued && same_cursor(draw, c))
        return tri_cursor_move(d, c->x, c->y) ? OS32_ERR_IO : 0;
    struct GfxCursorImage im = image(c);
    bool changed = !r->issued || draw->layers->current[1].cursor.pfn != c->cursor.pfn ||
                   draw->cursor_mode != d->mode.generation;
    /* A palette replacement can change the indices of an unchanged image. */
    if (!changed && d->mode.selected.bpp == 8) {
        struct tri_cursor_pair pair;
        if (tri_cursor_pixels(&im, NULL, c->colors->dac, 8, 8, &pair)) return OS32_ERR_IO;
        changed = pair.pixel[0] != d->cursor.bg || pair.pixel[1] != d->cursor.fg;
    }
    if (changed && (tri_cursor_convert(d, &im) ||
                    tri_cursor_colors(d, d->cursor.bg, d->cursor.fg) ||
                    tri_cursor_image(d, &im))) return OS32_ERR_IO;
    if (tri_cursor_move(d, c->x, c->y) || tri_cursor_show(d, c->visible))
        return OS32_ERR_IO;
    draw->cursor_mode = d->mode.generation;
    draw->cursor_colors = c->colors->generation;
    r->issued = 1;
    return 0;
}

static int stop(void *ctx, struct layer_res *r, u32 dl)
{
    struct trident_device *d = ((struct tri_draw *)ctx)->device;
    if (r->device_res == &d->video) return tri_video_stop(d, true) ? OS32_ERR_IO : 0;
    return tri_cursor_show(((struct tri_draw *)ctx)->device, false) ? OS32_ERR_IO : 0;
}

static void release(void *ctx, struct layer_res *r)
{
    /* Video is freed by stop. The mode owns the cursor reservation. */
}

const struct layer_io tri_layers = {bind, unbind, check, prepare, display, stop, release};
