#include "gfx2_sw.h"
#include "layer_private.h"
#include "paging.h"

void cursor_blend(struct layer_head *h, const struct layer_candidate *c,
                  int x, int y, u32 n, u8 *px)
{
    int left = x > c->box.x ? x : c->box.x;
    int right = c->box.x + c->box.w;
    if (right > x + (int)n) right = x + (int)n;
    if (left >= right) return;

    const u8 *image = P2V(c->cursor.pfn << 12);
    const u8 *src = image + 4 * ((y - c->y) * c->w + (left - c->x));
    u32 fmt = h->bind->alias->fmt;
    const u32 *pal = NULL;
    u32 count = 0;
    if (h->cpp == 1) {
        fmt = GFX2_FMT_INDEX8;
        if (c->colors) {
            pal = c->colors->logical;
            count = c->colors->count;
        } else {
            gfx2_session_colors(&gfx2_adapters[h->a], &pal, &count);
        }
    }
    px += (left - x) * h->cpp;
    for (int i = left; i < right; ++i, src += 4, px += h->cpp) {
        if (!src[3]) continue;
        u32 under = gfx2_to_argb(fmt, gfx2_px_read(px, fmt), pal);
        u32 rgb = gfx2_px_over(gfx2_px_read(src, GFX2_FMT_ARGB8888), under, 255);
        u32 raw;
        if (pal) raw = gfx2_px_quantize(rgb, pal, count);
        else gfx2_from_argb(fmt, rgb, &raw);
        gfx2_px_write(px, fmt, raw);
    }
}
