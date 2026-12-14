#include "gfx2_int.h"
#include "gfx2_fmt.h"
#include "layer_private.h"
#include "kmalloc.h"
#include "paging.h"
#include "kstring.h"

#define GFX2_RELEASE_DL 1000000u

static int pages_alloc(struct layer_pages *p, u32 bytes)
{
    u32 n = (bytes + PAGE_SIZE - 1) / PAGE_SIZE, pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, (int)n, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_arena_end(), 0, &pfn))
        return OS32_ERR_NOSPC;
    *p = (struct layer_pages){LEDGER_OWNER_KERNEL, pfn, n, bytes};
    kmemset((void *)P2V(pfn << 12), 0, n * PAGE_SIZE);
    return 0;
}

static void pages_free(struct layer_pages *p)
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
    h->a = a->index;
    h->ag = a->gen;
    h->head = head;
    h->cpp = fmt.cpp;
    h->base_pitch = s->w * h->cpp;
    h->row = kzalloc(s->w * (2 * h->cpp + 4));
    if (!h->row || (s->fmt && pages_alloc(&h->base, h->base_pitch * s->h))) {
        if (h->row) kfree(h->row);
        kfree(h);
        return OS32_ERR_NOSPC;
    }
    next->layers = h;
    return 0;
}

void layer_head_adopt(struct gfx2_binding *old, struct gfx2_binding *next)
{
    struct layer_head *h = next->layers, *prev = old->layers;
    GfxBackend *v1 = gfx2_adapters[h->a].v1;
    h->bind = old; /* Permanent slot, populated by the caller after invalidation. */
    h->bind_ctx = next->screen.ctx;
    if (prev) {
        h->overlay = prev->overlay;
        h->cursor_owner = prev->cursor_owner;
        kmemcpy(h->current, prev->current, sizeof(h->current));
        prev->overlay = NULL;
        kmemset(prev->current, 0, sizeof(prev->current));
    }
    h->io = v1->layers;
    if (h->io) h->io->bind(v1->native_provider, h->head, h->bind_ctx, h);
}

static void drop_current(struct layer_head *h)
{
    pages_free(&h->current[1].cursor);
    h->cursor_owner = 0;
    h->overlay = NULL;
    kmemset(h->current, 0, sizeof(h->current));
}

void gfx2_layer_lost(struct gfx2_adapter *a)
{
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (h) drop_current(h);
    }
}

void layer_head_free(struct gfx2_binding *b)
{
    struct layer_head *h = b->layers;
    if (!h) return;
    struct gfx2_adapter *a = &gfx2_adapters[h->a];
    if (a->state == GFX2_AD_OK && h->ag == a->gen && h->io) {
        for (int i = 1; i >= 0; --i) {
            if (!h->res[i].issued) continue;
            if (h->io->stop(h->bind_ctx, &h->res[i], GFX2_RELEASE_DL)) {
                gfx2_adapter_lost(a, 0);
                break;
            }
            h->io->release(h->bind_ctx, &h->res[i]);
        }
        if (a->state == GFX2_AD_OK) h->io->unbind(h->bind_ctx);
    }
    drop_current(h);
    pages_free(&h->base);
    kfree(h->row);
    kfree(h);
    b->layers = NULL;
}

static int overlaps(const struct gfx2_surf *s, const struct gfx2_surf *scan)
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
