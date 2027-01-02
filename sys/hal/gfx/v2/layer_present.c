#include "overlay.h"
#include "gfx2_sw.h"
#include "gfx2_int.h"
#include "layer_private.h"
#include "kstring.h"

void cursor_blend(struct layer_head *, const struct layer_candidate *, int, int, u32, u8 *);

static int hit(const struct layer_candidate *c, u32 how, int y0, int y1)
{
    return c->visible && !c->blit && c->how == how && c->box.w && c->box.h &&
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
    if (!layers[0].params.key_mode && hit(&layers[0], GFX2_HOW_HW, y, y + 1)) {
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
        /* The X bits of a pixel are not part of its color. */
        u32 mask = fmt == GFX2_FMT_XRGB8888 || fmt == GFX2_FMT_ARGB8888 ? 0xffffffu :
                   fmt == GFX2_FMT_XRGB1555 ? 0x7fffu : ~0u;
        while (l < r) {
            u32 argb[GFX2_VIDEO_BAND];
            int count = r - l > GFX2_VIDEO_BAND ? GFX2_VIDEO_BAND : r - l;
            video_sample_row(NULL, v, &s->blit, l, y, count, argb);
            for (int i = 0; i < count; ++i, ++l) {
                u32 raw;
                if (layers[0].params.key_mode &&
                    ((gfx2_px_read(px + (l - x) * h->cpp, fmt) ^ layers[0].params.key) & mask)) continue;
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

static int repaint(struct layer_head *h, const struct layer_candidate *layers, const GXRect *r)
{
    const struct native_ops *ops = h->bind->ops;
    int x = r->x, end = x + r->w;
    if (!r->w || !r->h) return 0;
    if (!h->bind->alias->fmt) {
        x &= ~7;
        end = (end + 7) & ~7;
        for (int y = r->y; y < r->y + r->h; ++y) {
            if (layers == h->current && !layer_rows_hit(h, y, y + 1)) continue;
            int rc = ops->base_row(h->bind_ctx, x, y, end - x, h->row);
            if (rc) return rc;
            compose(h, layers, x, y, end - x, h->row);
            rc = ops->front_row(h->bind_ctx, x, y, end - x, h->row);
            if (rc) return rc;
        }
        return 0;
    }
    u32 pitch = r->w * h->cpp;
    int rows = h->row_bytes / pitch;
    /* compose() blacks out the whole box of an unkeyed hardware video, so do
     * not read it back from VRAM first. */
    const struct layer_candidate *v = &layers[0];
    bool black = hit(v, GFX2_HOW_HW, r->y, r->y + r->h) && !v->params.key_mode &&
                 v->box.x == r->x && v->box.y == r->y &&
                 v->box.w == r->w && v->box.h == r->h;
    for (int y = r->y; y < r->y + r->h; y += rows) {
        int left = r->y + r->h - y;
        struct gfx2_rect band = {x, y, r->w, left < rows ? left : rows};
        int rc = black ? 0 : ops->rows(h->bind_ctx, 0, &band, h->row, pitch);
        if (rc) return rc;
        for (int i = 0; i < band.h; ++i) {
            u8 *line = h->row + i * pitch;
            compose(h, layers, x, y + i, r->w, line);
            rc = ops->front_row(h->bind_ctx, x, y + i, r->w, line);
            if (rc) return rc;
        }
    }
    return 0;
}

int layer_repaint(struct layer_head *h, const GXRect *r)
{
    return repaint(h, h->current, r);
}

/* Recompose each distinct front box with the candidate layers. */
int layer_repaint_change(struct layer_head *h, const struct layer_candidate *layers, u32 kind)
{
    for (u32 i = 0; i < 2; ++i) {
        if (kind < 2 && kind != i && h->current[i].how == layers[i].how) continue;
        GXRect previous = {0};
        for (int j = 0; j < 2; ++j) {
            const struct layer_candidate *c = j ? &layers[i] : &h->current[i];
            if (!c->visible || !c->box.w || !c->box.h) continue;
            if (i == 1 && c->how == GFX2_HOW_HW) continue;
            GXRect b = layer_clip(h, c->box);
            if (b.x == previous.x && b.y == previous.y &&
                b.w == previous.w && b.h == previous.h) continue;
            previous = b;
            int rc;
            if (layers[0].blit && !(layers[1].visible && layers[1].how == GFX2_HOW_SW &&
                                    overlay_overlap(layers[1].box, b))) {
                struct gfx2_rect band = {b.x, b.y, b.w, b.h};
                rc = h->bind->ops->present(h->bind_ctx, &band);
            } else {
                rc = repaint(h, layers, &b);
            }
            if (rc) return rc;
        }
    }
    return 0;
}

static int present_band(struct layer_head *h, const struct gfx2_rect *band)
{
    struct gfx2_binding *b = h->bind;
    struct gfx2_adapter *a = &gfx2_adapters[h->a];
    struct gfx2_surf *front = b->ops->present_emit && b->backing ? gfx2_head_scan(a, h->head) : NULL;
    if (!front) return b->ops->present(h->bind_ctx, band);
    u32 f = gfx2_fence_reserve(a);
    if (!f) return OS32_ERR_STALE;
    int rc = b->ops->present_emit(h->bind_ctx, band);
    if (rc) {
        gfx2_fence_abandon(a, f);
        return rc == OS32_ERR_NOSYS ? b->ops->present(h->bind_ctx, band) : rc;
    }
    /* CPU access, flips and release of either surface wait for this fence. */
    rc = gfx2_fence_commit(a, f, front, b->backing);
    if (rc) return rc;
    /* A back end may hold queued commands until it is told to start. */
    rc = a->be->kick(a->ctx);
    if (rc) gfx2_fence_commit_fail(a, f, front, b->backing, rc);
    return rc;
}

int layer_present(struct layer_head *h, const GXRect *r)
{
    const struct native_ops *ops = h->bind->ops;
    int rc;
    h->done = 0;
    while (h->done < (u32)r->h) {
        struct gfx2_rect band = {r->x, r->y + (int)h->done, r->w, 1};
        int y = band.y;
        if (h->bind->top_copy) {
            u32 pitch = r->w * h->cpp;
            int rows = h->row_bytes / pitch, H = h->bind->screen.draw.h;
            band.h = r->y + r->h - y < rows ? r->y + r->h - y : rows;
            rc = ops->rows(h->bind_ctx, 0, &band, h->row, pitch);
            for (int i = 0; !rc && i < band.h; ++i) {
                rc = ops->front_row(h->bind_ctx, r->x, (y + i + H - h->bind->top) % H,
                                    r->w, h->row + i * pitch);
                if (rc) h->done += i;
            }
        } else if (h->bind->alias->fmt && layer_rows_hit(h, y, y + 1)) {
            u32 pitch = r->w * h->cpp;
            int rows = h->row_bytes / pitch;
            while (band.h < rows && y + band.h < r->y + r->h &&
                   layer_rows_hit(h, y + band.h, y + band.h + 1))
                ++band.h;
            rc = ops->rows(h->bind_ctx, 0, &band, h->row, pitch);
            for (int i = 0; !rc && i < band.h; ++i) {
                u8 *line = h->row + i * pitch;
                layer_compose_row(h, r->x, y + i, r->w, line);
                rc = ops->front_row(h->bind_ctx, r->x, y + i, r->w, line);
                if (rc) h->done += i;
            }
        } else {
            int end = r->y + r->h;
            if (h->bind->alias->fmt) {
                if (hit(&h->current[0], GFX2_HOW_HW, y, end)) end = h->current[0].box.y;
                if (hit(&h->current[0], GFX2_HOW_SW, y, end)) end = h->current[0].box.y;
                if (hit(&h->current[1], GFX2_HOW_SW, y, end)) end = h->current[1].box.y;
            }
            band.h = end - y;
            rc = present_band(h, &band);
        }
        if (rc) goto failed;
        h->done += band.h;
    }
    if (h->current[0].visible && h->current[0].blit) {
        rc = overlay_blit_emit(h, &h->current[0], r);
        if (rc) {
            h->done = 0;
            goto failed;
        }
    }
    return 0;

failed:
    if (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS &&
        rc != OS32_ERR_BUSY && rc != OS32_ERR_NOSPC)
        gfx2_adapter_lost(&gfx2_adapters[h->a], 0);
    return rc;
}
