#include "overlay.h"
#include "gfx2_sw.h"
#include "gfx2_int.h"
#include "layer_private.h"
#include "paging.h"
#include "kstring.h"

void cursor_blend(struct layer_head *, const struct layer_candidate *, int, int, u32, u8 *);

static int hit(const struct layer_candidate *c, u32 how, int y0, int y1)
{
    return c->visible && c->how == how && c->box.w && c->box.h &&
           y0 < c->box.y + c->box.h && y1 > c->box.y;
}

int layer_rows_hit(const struct layer_head *h, int y0, int y1)
{
    return hit(&h->current[0], GFX2_HOW_SW, y0, y1) ||
           hit(&h->current[0], GFX2_HOW_HW, y0, y1) ||
           hit(&h->current[1], GFX2_HOW_SW, y0, y1);
}

static void compose(struct layer_head *h, const struct layer_candidate *layers,
                    int x, int y, u32 n, u8 *px)
{
    if (hit(&layers[0], GFX2_HOW_HW, y, y + 1)) {
        GXRect b = layers[0].box;
        int l = b.x > x ? b.x : x, r = b.x + b.w;
        if (r > x + (int)n) r = x + (int)n;
        if (l < r) kmemset(px + (l - x) * h->cpp, 0, (r - l) * h->cpp);
    }
    if (hit(&layers[0], GFX2_HOW_SW, y, y + 1)) {
        const struct video_read_view *v = layers[0].video;
        // image is the first member, including during a candidate repaint.
        const struct overlay_state *s = (const struct overlay_state *)v;
        GXRect b = layers[0].box;
        int l = b.x > x ? b.x : x, r = b.x + b.w;
        if (r > x + (int)n) r = x + (int)n;
        u32 fmt = h->cpp == 1 ? GFX2_FMT_INDEX8 : h->bind->alias->fmt;
        const struct layer_colors *colors = layers[0].colors;
        while (l < r) {
            u32 argb[GFX2_VIDEO_BAND];
            int count = r - l > GFX2_VIDEO_BAND ? GFX2_VIDEO_BAND : r - l;
            video_sample_row(NULL, v, &s->blit, l, y, count, argb);
            for (int i = 0; i < count; ++i, ++l) {
                u32 raw;
                if (h->cpp == 1) raw = gfx2_px_quantize(argb[i], colors->logical, colors->count);
                else gfx2_from_argb(fmt, argb[i], &raw);
                gfx2_px_write(px + (l - x) * h->cpp, fmt, raw);
            }
        }
    }
    if (hit(&layers[1], GFX2_HOW_SW, y, y + 1))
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

static int repaint(struct layer_head *h, const struct layer_candidate *layers, const GXRect *r)
{
    const struct native_ops *ops = h->bind->ops;
    int x = r->x, end = x + r->w;
    if (!h->base.n) {
        x &= ~7;
        end = (end + 7) & ~7;
    }
    for (int y = r->y; y < r->y + r->h; ++y) {
        // Only legacy planar stores already put the base on screen.
        if (!h->base.n && layers == h->current && !layer_rows_hit(h, y, y + 1)) continue;
        if (h->base.n) kmemcpy(h->row, base(h, x, y), (end - x) * h->cpp);
        else {
            int rc = ops->base_row(h->bind_ctx, x, y, end - x, h->row);
            if (rc) return rc;
        }
        compose(h, layers, x, y, end - x, h->row);
        int rc = ops->front_row(h->bind_ctx, x, y, end - x, h->row);
        if (rc) return rc;
    }
    return 0;
}

int layer_repaint(struct layer_head *h, const GXRect *r)
{
    return repaint(h, h->current, r);
}

/* Sort at most four boxes by left edge, then merge the active spans on each row. */
int layer_repaint_change(struct layer_head *h, const struct layer_candidate *layers, u32 kind)
{
    GXRect boxes[4];
    int n = 0, top = h->bind->alias->h, bottom = 0;
    for (u32 i = 0; i < 2; ++i) {
        if (kind < 2 && kind != i && h->current[i].how == layers[i].how) continue;
        for (int j = 0; j < 2; ++j) {
            const struct layer_candidate *c = j ? &layers[i] : &h->current[i];
            if (!c->visible || !c->box.w || !c->box.h) continue;
            GXRect b = layer_clip(h, c->box);
            if (!b.w) continue;
            if (!h->base.n) {
                int end = (b.x + b.w + 7) & ~7;
                b.x &= ~7;
                b.w = end - b.x;
            }
            if (b.y < top) top = b.y;
            if (b.y + b.h > bottom) bottom = b.y + b.h;
            int k = n++;
            while (k && boxes[k-1].x > b.x) {
                boxes[k] = boxes[k-1];
                --k;
            }
            boxes[k] = b;
        }
    }
    for (int y = top; y < bottom; ++y) {
        int rc;
        GXRect span = {0, y, 0, 1};
        for (int i = 0; i < n; ++i) {
            GXRect b = boxes[i];
            if (y < b.y || y >= b.y + b.h) continue;
            if (!span.w || b.x > span.x + span.w) {
                if (span.w && (rc = repaint(h, layers, &span))) return rc;
                span.x = b.x;
                span.w = b.w;
            } else if (b.x + b.w > span.x + span.w)
                span.w = b.x + b.w - span.x;
        }
        if (span.w && (rc = repaint(h, layers, &span))) return rc;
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
            if (h->base.n) {
                if (hit(&h->current[0], GFX2_HOW_HW, y, end)) end = h->current[0].box.y;
                if (hit(&h->current[0], GFX2_HOW_SW, y, end)) end = h->current[0].box.y;
                if (hit(&h->current[1], GFX2_HOW_SW, y, end)) end = h->current[1].box.y;
            }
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
