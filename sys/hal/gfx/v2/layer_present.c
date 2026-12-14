#include "gfx2_int.h"
#include "layer_private.h"
#include "paging.h"
#include "kstring.h"

void cursor_blend(struct layer_head *, const struct layer_candidate *, int, int, u32, u8 *);

static int hit(const struct layer_candidate *c, int y0, int y1)
{
    return c->visible && c->how == GFX2_HOW_SW && c->box.w && c->box.h &&
           y0 < c->box.y + c->box.h && y1 > c->box.y;
}

int layer_rows_hit(const struct layer_head *h, int y0, int y1)
{
    return hit(&h->current[1], y0, y1);
}

static void compose(struct layer_head *h, const struct layer_candidate *layers,
                    int x, int y, u32 n, u8 *px)
{
    if (hit(&layers[1], y, y + 1))
        cursor_blend(h, &layers[1], x, y, n, px);
}

void layer_compose_row(struct layer_head *h, int x, int y, u32 n, u8 *px)
{
    compose(h, h->current, x, y, n, px);
}

static u8 *base(struct layer_head *h, int x, int y)
{
    return (u8 *)P2V(h->base.pfn << 12) + y * h->base_pitch + x * h->cpp;
}

int layer_repaint(struct layer_head *h, const GXRect *r)
{
    const struct native_ops *ops = h->bind->ops;
    int x = r->x, end = x + r->w;
    if (!h->base.n) {
        x &= ~7;
        end = (end + 7) & ~7;
    }
    for (int y = r->y; y < r->y + r->h; ++y) {
        if (h->base.n) kmemcpy(h->row, base(h, x, y), (end - x) * h->cpp);
        else {
            int rc = ops->base_row(h->bind_ctx, x, y, end - x, h->row);
            if (rc) return rc;
        }
        layer_compose_row(h, x, y, end - x, h->row);
        int rc = ops->front_row(h->bind_ctx, x, y, end - x, h->row);
        if (rc) return rc;
    }
    return 0;
}

static int present_band(struct layer_head *h, struct gfx2_rect *r)
{
    const struct native_ops *ops = h->bind->ops;
    int rc = ops->present(h->bind_ctx, r);
    if (rc || !h->base.n) return rc;
    /* The front has advanced. A rejected readback is now a device fault too. */
    rc = ops->rows(h->bind_ctx, 0, r, base(h, r->x, r->y), h->base_pitch);
    return rc ? OS32_ERR_IO : 0;
}

static int present_row(struct layer_head *h, struct gfx2_rect *r, const u8 *src)
{
    const struct native_ops *ops = h->bind->ops;
    u32 bytes = r->w * h->cpp;
    if (!src) {
        u8 *draw = h->row + h->base_pitch;
        int rc = ops->rows(h->bind_ctx, 0, r, draw, bytes);
        if (rc) return rc;
        src = draw;
    }
    kmemcpy(h->row, src, bytes);
    layer_compose_row(h, r->x, r->y, r->w, h->row);
    int rc = ops->front_row(h->bind_ctx, r->x, r->y, r->w, h->row);
    if (!rc) kmemcpy(base(h, r->x, r->y), src, bytes);
    return rc;
}

int layer_present(struct layer_head *h, const GXRect *r, const void *candidate, u32 pitch)
{
    const u8 *raw = candidate;
    h->done = 0;
    while (h->done < (u32)r->h) {
        struct gfx2_rect band = {r->x, r->y + (int)h->done, r->w, 1};
        int y = band.y, rc;
        if (raw || (h->base.n && layer_rows_hit(h, y, y + 1))) {
            rc = present_row(h, &band, raw ? raw + h->done * pitch : NULL);
        } else {
            int end = r->y + r->h;
            if (h->base.n && layer_rows_hit(h, y, end)) end = h->current[1].box.y;
            band.h = end - y;
            rc = present_band(h, &band);
        }
        if (rc) {
            if (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS &&
                rc != OS32_ERR_BUSY && rc != OS32_ERR_NOSPC)
                gfx2_adapter_lost(&gfx2_adapters[h->a], 0);
            return rc;
        }
        h->done += band.h;
    }
    return 0;
}
