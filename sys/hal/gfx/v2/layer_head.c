#include "overlay.h"
#include "gfx2_int.h"
#include "gfx2_exec.h"
#include "gfx2_fmt.h"
#include "layer_private.h"
#include "kmalloc.h"
#include "paging.h"
#include "kstring.h"

struct overlay_trace overlay_trace;

#define GFX2_RELEASE_DL 1000000u

static struct parked_layers {
    struct overlay_state *overlay;
    struct layer_candidate current[2];
    u32 cursor_owner;
} parked[2];

int pages_alloc(struct layer_pages *p, u32 bytes)
{
    u32 n = (bytes + PAGE_SIZE - 1) / PAGE_SIZE, pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, (int)n, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), 0, &pfn))
        return OS32_ERR_NOSPC;
    *p = (struct layer_pages){LEDGER_OWNER_KERNEL, pfn, n, bytes};
    kmemset((void *)P2V(pfn << 12), 0, n * PAGE_SIZE);
    return 0;
}

void pages_free(struct layer_pages *p)
{
    if (p->n) pgalloc_free_n_owner(p->owner, p->pfn, (int)p->n);
    *p = (struct layer_pages){0};
}

int layer_head_new(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next)
{
    const struct gfx2_surf *s = next->alias;
    struct gfx2_fmt_info fmt = {.cpp = 1};
    if (s->fmt && gfx2_fmt_info(s->fmt, &fmt)) return OS32_ERR_INVAL;
    struct layer_head *h = kzalloc(sizeof(*h));
    if (!h) return OS32_ERR_NOSPC;
    h->trace = &overlay_trace;
    h->a = a->index;
    h->ag = a->gen;
    h->head = head;
    h->cpp = fmt.cpp;
    h->row_bytes = s->w * h->cpp;
    if (h->row_bytes < 64 * 64 * 4) h->row_bytes = 64 * 64 * 4;
    h->row = kzalloc(h->row_bytes);
    if (!h->row) {
        kfree(h);
        return OS32_ERR_NOSPC;
    }
    next->layers = h;
    return 0;
}

void layer_head_adopt(struct gfx2_binding *old, struct gfx2_binding *next)
{
    struct layer_head *h = next->layers, *prev = old->layers;
    h->bind = old; /* Permanent slot, populated by the caller after invalidation. */
    h->bind_ctx = next->screen.ctx;
    if (prev) {
        h->overlay = prev->overlay;
        h->cursor_owner = prev->cursor_owner;
        kmemcpy(h->current, prev->current, sizeof(h->current));
        for (int i = 0; i < 2; ++i) h->current[i].colors = &h->colors;
        prev->overlay = NULL;
        prev->cursor_owner = 0;
        kmemset(prev->current, 0, sizeof(prev->current));
    } else {
        /* The first DRAW starts hidden, even if raw left the cursor visible. */
        struct gfx2_adapter *a = gfx2_adapter_get(h->a);
        if (a->be->cursor_show) (void)a->be->cursor_show(a->ctx, h->head, 0);
    }
}

int layer_head_stop(struct layer_head *h, u32 dl_us)
{
    for (int i = 1; i >= 0; --i) {
        if (!h->res[i].issued) continue;
        int rc = h->io->stop(h->bind_ctx, &h->res[i], dl_us);
        if (rc) {
            if (overlay_trace.active && !overlay_trace.rc) overlay_trace.rc = rc;
            gfx2_adapter_lost(&gfx2_adapters[h->a], 0);
            return OS32_ERR_IO;
        }
        h->io->release(h->bind_ctx, &h->res[i]);
        h->res[i] = (struct layer_res){0};
    }
    return 0;
}

static void drop_current(struct layer_head *h)
{
    pages_free(&h->current[1].cursor);
    h->cursor_owner = 0;
    overlay_drop(h->overlay);
    h->overlay = NULL;
    kmemset(h->current, 0, sizeof(h->current));
}

void gfx2_layer_park_drop(void)
{
    for (u32 i = 0; i < 2; ++i) {
        pages_free(&parked[i].current[1].cursor);
        overlay_drop(parked[i].overlay);
        parked[i] = (struct parked_layers){0};
    }
}

void gfx2_layer_lost(struct gfx2_adapter *a)
{
    gfx2_layer_park_drop();
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (h) drop_current(h);
    }
}

int gfx2_layer_park(struct gfx2_adapter *a)
{
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (!h) continue;
        if (layer_head_stop(h, GFX2_RELEASE_DL)) return OS32_ERR_IO;
        parked[i] = (struct parked_layers){h->overlay, {h->current[0], h->current[1]},
                                            h->cursor_owner};
        h->overlay = NULL;
        h->cursor_owner = 0;
        kmemset(h->current, 0, sizeof(h->current));
    }
    return 0;
}

void layer_head_free(struct gfx2_binding *b)
{
    struct layer_head *h = b->layers;
    if (!h) return;
    struct gfx2_adapter *a = &gfx2_adapters[h->a];
    if (a->state == GFX2_AD_OK && h->ag == a->gen && h->io) {
        if (!layer_head_stop(h, GFX2_RELEASE_DL)) h->io->unbind(h->bind_ctx);
    }
    drop_current(h);
    kfree(h->row);
    kfree(h);
    b->layers = NULL;
}

GXRect layer_clip(const struct layer_head *h, GXRect b)
{
    if (b.x < 0) { b.w += b.x; b.x = 0; }
    if (b.y < 0) { b.h += b.y; b.y = 0; }
    int w = (int)h->bind->alias->w - b.x, height = (int)h->bind->alias->h - b.y;
    if (b.w > w) b.w = w;
    if (b.h > height) b.h = height;
    return b.w > 0 && b.h > 0 ? b : (GXRect){0};
}

static int same_rect(GXRect a, GXRect b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static int address_only(const struct layer_candidate *old, const struct layer_candidate *next)
{
    const struct layer_video_params *a = &old->params, *b = &next->params;
    if (!old->frame[0] || !next->frame[0] || old->how != GFX2_HOW_HW ||
        next->how != old->how || next->blit != old->blit ||
        old->mode != next->mode || !same_rect(old->box, next->box) ||
        !same_rect(a->src, b->src) || !same_rect(a->target, b->target) ||
        a->filter != b->filter || a->key_mode != b->key_mode || a->key != b->key ||
        a->fmt != b->fmt || old->w != next->w || old->h != next->h) return 0;
    for (u32 i = 0; i < 3; ++i) {
        if (!old->frame[i] && !next->frame[i]) continue;
        if (!old->frame[i] || !next->frame[i] ||
            old->frame[i]->pitch != next->frame[i]->pitch) return 0;
    }
    return 1;
}

static int reroute(struct layer_head *h, struct layer_candidate *c)
{
    const struct layer_video_params *v = &c->params;
    GFX2_VideoOverlaySet set = {.head = h->head, .src = v->src, .target = v->target,
        .filter = v->filter, .key_mode = v->key_mode, .key = v->key,
        .f = {.fmt = v->fmt, .w = c->w, .h = c->h}};
    struct video_plan p = {.how = GFX2_HOW_SW};
    for (; p.n < 3 && c->frame[p.n]; ++p.n)
        p.plane[p.n].s = c->frame[p.n];
    return overlay_route(h, &set, p.n ? &p : NULL, &c->how, &c->blit);
}

static void layer_colors_set(struct layer_head *h, u32 first, u32 count, const u32 *effective)
{
    struct layer_colors *p = &h->colors;
    p->count = h->bind->alias->fmt ? 256 : 16;
    kmemcpy(p->logical, gfx2_pal, sizeof(p->logical));
    if (count) kmemcpy(p->logical + first, effective, count * sizeof(u32));
    kmemcpy(p->dac, p->logical, sizeof(p->dac));
}

static int transition(struct layer_head *h, u32 kind, struct layer_candidate c[2], u32 dl_us)
{
    struct gfx2_adapter *a = &gfx2_adapters[h->a];
    struct layer_res res[2] = {0};
    int rc;
    if (!h->colors.count) layer_colors_set(h, 0, 0, NULL);
    if (kind == 2) {
        c[0].box = c[0].params.target;
        c[1].box = (GXRect){c[1].x, c[1].y, c[1].w, c[1].h};
    }
    for (u32 i = 0; i < 2; ++i) {
        c[i].kind = i;
        c[i].mode = h->bind->mode_id;
        c[i].colors = &h->colors;
        c[i].clip = layer_clip(h, c[i].box);
        c[i].box = c[i].clip;
        if (!c[i].visible || !c[i].box.w) {
            c[i].how = c[i].blit = 0;
            continue;
        }
        if (!i && (c[i].video || c[i].frame[0])) {
            if (kind != 0) {
                rc = reroute(h, &c[i]);
                if (rc) return rc;
            } else if ((c[0].blit || h->res[0].issued) && address_only(&h->current[0], &c[0])) {
                res[0] = h->res[0];
                rc = c[0].blit ? overlay_blit_emit(h, &c[0], &c[0].clip) :
                     h->io->display(h->bind_ctx, &c[0], &res[0], dl_us);
                if (rc) return rc;
                h->res[0] = res[0];
                h->current[0] = c[0];
                return 0;
            }
            continue;
        }
        c[i].how = GFX2_HOW_SW;
        if (h->io) {
            rc = h->io->check(h->bind_ctx, &c[i], &c[i].how);
            if (rc) return rc;
        }
    }
    if (c[0].how == GFX2_HOW_HW && c[1].how == GFX2_HOW_SW && overlay_overlap(c[0].box, c[1].box)) {
        c[0].how = GFX2_HOW_SW;
        c[0].blit = 0;
    }

    for (int i = 0; i < 2; ++i) {
        if (c[i].blit || c[i].how != GFX2_HOW_HW) continue;
        if (i == 1) res[i] = h->res[i]; /* Fixed cursor reservation. */
        rc = h->io->prepare(h->bind_ctx, &c[i], &res[i], dl_us);
        if (rc == OS32_ERR_NOSPC || rc == OS32_ERR_NOSYS) {
            c[i].how = GFX2_HOW_SW;
            res[i] = (struct layer_res){0};
        } else if (rc) goto reject;
    }
    if (c[0].how == GFX2_HOW_HW && c[1].how == GFX2_HOW_SW && overlay_overlap(c[0].box, c[1].box)) {
        if (res[0].device_res && res[0].device_res != h->res[0].device_res)
            h->io->release(h->bind_ctx, &res[0]);
        res[0] = (struct layer_res){0};
        c[0].how = GFX2_HOW_SW;
        c[0].blit = 0;
    }
    if (h->bind->top_how && (c[0].visible ||
                             (c[1].visible && c[1].how == GFX2_HOW_SW))) {
        rc = OS32_ERR_BUSY; goto reject;
    }
    if (c[0].frame[0] && c[0].how == GFX2_HOW_SW) {
        rc = video_snapshot_frames((struct video_read_view *)c[0].video);
        if (rc) goto reject;
    }
    if (a->fence.issued != a->fence.completed) {
        rc = gfx2_fence_wait_k(a, a->fence.issued, dl_us);
        if (rc) { rc = OS32_ERR_IO; goto reject; }
    }
    const char *operation = "stop";
    for (int i = 1; i >= 0; --i) {
        struct layer_res old = h->res[i];
        if (!old.issued || (!c[i].blit && c[i].how == GFX2_HOW_HW && old.device_res == res[i].device_res))
            continue;
        rc = h->io->stop(h->bind_ctx, &old, dl_us);
        if (rc) goto lost;
        h->io->release(h->bind_ctx, &old);
    }
    operation = "repaint";
    rc = layer_repaint_change(h, c, kind);
    if (rc) goto lost;
    if (overlay_trace.active) {
        overlay_mark("ALL");
        overlay_trace = (struct overlay_trace){0};
    }
    operation = "display";
    for (int i = 0; i < 2; ++i) {
        if (c[i].blit || c[i].how != GFX2_HOW_HW) continue;
        rc = h->io->display(h->bind_ctx, &c[i], &res[i], dl_us);
        if (rc) goto lost;
    }
    if (c[0].visible && c[0].blit && (kind != 1 || !h->current[0].blit)) {
        operation = "blit";
        rc = overlay_blit_emit(h, &c[0], &c[0].clip);
        if (rc) goto lost;
    }
    kmemcpy(h->current, c, sizeof(h->current));
    kmemcpy(h->res, res, sizeof(res));
    return 0;

reject:
    for (int i = 0; i < 2; ++i)
        if (res[i].device_res && res[i].device_res != h->res[i].device_res)
            h->io->release(h->bind_ctx, &res[i]);
    return rc;
lost:
    if (!kind && !overlay_trace.active) overlay_trace.stage = operation;
    if (overlay_trace.stage && !overlay_trace.rc) overlay_trace.rc = rc;
    gfx2_adapter_lost(a, 0);
    return OS32_ERR_IO;
}

int layer_set(struct layer_head *h, u32 kind, const struct layer_candidate *next, u32 dl_us)
{
    struct layer_candidate c[2] = {h->current[0], h->current[1]};
    if (next) c[kind] = *next;
    return transition(h, kind, c, dl_us);
}

int layer_reeval(struct layer_head *h, u32 dl_us)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    /* No display work to order against earlier DRAW fences. */
    if (!h->current[0].visible && !h->current[1].visible) return 0;
    return layer_set(h, 2, NULL, dl_us);
}

int gfx2_layer_unpark(struct gfx2_adapter *a)
{
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (!h) continue;
        struct parked_layers *p = &parked[i];
        struct layer_candidate c[2] = {p->current[0], p->current[1]};
        if (transition(h, 2, c, GFX2_RELEASE_DL)) {
            if (a->state == GFX2_AD_OK) gfx2_adapter_lost(a, 0);
            return OS32_ERR_IO;
        }
        h->overlay = p->overlay;
        h->cursor_owner = p->cursor_owner;
        *p = (struct parked_layers){0};
    }
    return 0;
}

int gfx2_layer_recolor(struct gfx2_adapter *a, u32 first, u32 count, const u32 *effective)
{
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (!h) continue;
        layer_colors_set(h, first, count, effective);
        if (!h->current[0].visible && !h->current[1].visible) continue;
        int rc = layer_reeval(h, GFX2_RELEASE_DL);
        if (rc) {
            if (a->state == GFX2_AD_OK) gfx2_adapter_lost(a, 0);
            return OS32_ERR_IO;
        }
    }
    return 0;
}

void gfx2_layer_owner_exit(u32 owner)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; ++i) {
        struct gfx2_adapter *a = &gfx2_adapters[i];
        for (u32 j = 0; j < a->heads; ++j) {
            struct layer_head *h = a->head[j].binding.layers;
            if (!h) continue;
            if (h->overlay && h->overlay->owner == owner) {
                if (a->state == GFX2_AD_OK &&
                    layer_set(h, 0, &(struct layer_candidate){0}, GFX2_RELEASE_DL)) continue;
                h->current[0] = (struct layer_candidate){0};
                overlay_drop(h->overlay);
                h->overlay = NULL;
            }
            if (h->cursor_owner != owner) continue;
            struct layer_pages old = h->current[1].cursor;
            if (a->state == GFX2_AD_OK &&
                layer_set(h, 1, &(struct layer_candidate){0}, GFX2_RELEASE_DL)) continue;
            h->current[1] = (struct layer_candidate){0};
            h->cursor_owner = 0;
            pages_free(&old);
        }
    }
}

static __attribute__((noinline)) int overlaps(const struct gfx2_surf *s, const struct gfx2_surf *scan)
{
    if (!scan || s->pool != scan->pool || s->adapter != scan->adapter) return 0;
    if (s->pool == GFX2_POOL_GART) return s == scan;
    unsigned long long x = s->pool == GFX2_POOL_VRAM ? s->gpu_off : (uptr)s->kva;
    unsigned long long y = scan->pool == GFX2_POOL_VRAM ? scan->gpu_off : (uptr)scan->kva;
    return x < y + scan->bytes && y < x + s->bytes;
}

int layer_scan_head(struct gfx2_adapter *a, const struct gfx2_surf *s, u32 except, u32 *head)
{
    for (u32 i = 0; i < a->heads; ++i) {
        if (i == except) continue;
        const struct gfx2_head *h = &a->head[i];
        const struct gfx2_surf *scan = h->scan_sid ? &gfx2_surfs[h->scan_sid % GFX2_MAX_SURFACES]
            : gfx2_find_alias(a->index, i, GFX2_ROLE_DISPLAY);
        if (overlaps(s, scan) ||
            (h->pend_sid && overlaps(s, &gfx2_surfs[h->pend_sid % GFX2_MAX_SURFACES]))) {
            *head = i;
            return 1;
        }
    }
    return 0;
}

int layer_raw_busy(struct gfx2_adapter *a, const struct gfx2_surf *s)
{
    u32 head, mode;
    GfxSyncCtx *ctx;
    if (s->scan_ref) {
        for (u32 i = 0; i < a->heads; ++i) {
            const struct layer_head *h = a->head[i].binding.layers;
            for (u32 j = 0; j < 3; ++j)
                if (h && h->current[0].frame[j] == s)
                    return 1;
        }
    }
    if (!layer_scan_head(a, s, ~0u, &head) || !a->head[head].binding.alias) return 0;
    /* Only the SHADOW alias refers to CLIENT instead of the scan. */
    if ((s->flags & GFX2_SF_ALIAS) && !gfx2_sync_get(a, head, &ctx, &mode) &&
        mode == GFXSYNC_SHADOW) return 0;
    return 1;
}
