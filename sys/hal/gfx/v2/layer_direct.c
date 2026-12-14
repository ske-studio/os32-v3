#include "gfx2_sw.h"
#include "layer_private.h"
#include "paging.h"
#include "kstring.h"

static __attribute__((noinline)) void include_box(GXRect *r, GXRect b)
{
    if (!b.w || !b.h) return;
    if (!r->w) { *r = b; return; }
    int right = r->x + r->w, bottom = r->y + r->h;
    if (b.x < r->x) r->x = b.x;
    if (b.y < r->y) r->y = b.y;
    if (b.x + b.w > right) right = b.x + b.w;
    if (b.y + b.h > bottom) bottom = b.y + b.h;
    r->w = right - r->x;
    r->h = bottom - r->y;
}

int layer_direct_add(struct layer_direct *d, struct gfx2_surf *s,
                     const struct gfx2_rect *range, u32 access)
{
    struct gfx2_adapter *a = gfx2_adapter_get(s->adapter);
    u32 i;
    if (s->role == GFX2_ROLE_DRAW || !layer_scan_head(a, s, ~0u, &i)) return 0;
    struct layer_head *h = a->head[i].binding.layers;
    if (!h) return 0;
    /* SHADOW commits the RAM alias to front and B at raw present. */
    GfxSyncCtx *ctx;
    u32 mode;
    if (!gfx2_sync_get(a, i, &ctx, &mode) && mode == GFXSYNC_SHADOW) return 0;
    if (h->locked_surf) return OS32_ERR_BUSY;
    u32 n = 0;
    while (n < d->nheads && d->heads[n].head != h) ++n;
    struct layer_direct_head *p = &d->heads[n];
    if (n == d->nheads) {
        *p = (struct layer_direct_head){.head = h, .scan = s};
        ++d->nheads;
    }
    p->access |= access;
    GXRect r = range ? (GXRect){range->x, range->y, range->w, range->h}
                     : (GXRect){0, 0, s->w, s->h};
    include_box(&p->take, layer_clip(h, r));
    return 0;
}

static int fault(struct layer_head *h)
{
    gfx2_adapter_lost(&gfx2_adapters[h->a], 0);
    return OS32_ERR_IO;
}

int layer_direct_begin(struct layer_direct *d, u32 dl_us)
{
    for (u32 i = 0; i < d->nheads; ++i) {
        struct layer_direct_head *p = &d->heads[i];
        if (p->scan->staging) continue; /* lock never touches the front */
        int rc = gfx2_surf_quiesce(p->scan, dl_us);
        if (rc) return rc;
    }
    for (u32 i = 0; i < d->nheads; ++i) {
        struct layer_direct_head *p = &d->heads[i];
        struct layer_head *h = p->head;
        if (p->scan->staging) continue;
        for (int k = 1; k >= 0; --k) {
            if (!h->res[k].issued) continue;
            if (h->io->stop(h->bind_ctx, &h->res[k], dl_us)) return fault(h);
            p->stopped_layers |= 1u << k;
            include_box(&p->take, h->current[k].clip);
        }
        u32 visible[2] = {h->current[0].visible, h->current[1].visible};
        h->current[0].visible = h->current[1].visible = 0;
        int rc = layer_repaint(h, &p->take);
        h->current[0].visible = visible[0];
        h->current[1].visible = visible[1];
        if (rc) return fault(h);
    }
    return 0;
}

static int capture(struct layer_direct_head *p)
{
    struct gfx2_surf *s = p->scan;
    struct layer_head *h = p->head;
    GXRect r = p->take;
    u8 *dst = (u8 *)P2V(h->base.pfn << 12) + r.y * h->base_pitch + r.x * h->cpp;
    if (!s->kva) {
        struct gfx2_ext_exec x = {0};
        x.ex.src = s;
        x.ex.sv = (struct gfx2_view){.pitch = s->pitch, .fmt = s->fmt, .w = s->w, .h = s->h};
        x.ex.plan.get[0] = EDGE_PCI;
        struct gfx2_rect box = {r.x, r.y, r.w, r.h};
        return gfx2_transfer_rows(&gfx2_adapters[h->a], &x, 0, 0, &box, dst, h->base_pitch, NULL);
    }
    for (int y = 0; y < r.h; ++y)
        kmemcpy(dst + y * h->base_pitch, (u8 *)s->kva + (r.y + y) * s->pitch + r.x * h->cpp,
                r.w * h->cpp);
    return 0;
}

int layer_direct_finish(struct layer_direct *d, int rc, u32 f, u32 dl_us)
{
    if (!d->nheads || (rc && rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS)) return rc;
    struct gfx2_adapter *a = &gfx2_adapters[d->heads[0].head->a];
    if (a->state != GFX2_AD_OK) return rc;
    if (f && gfx2_fence_wait_k(a, f, dl_us)) return rc ? rc : OS32_ERR_IO;
    for (u32 i = 0; i < d->nheads; ++i) {
        struct layer_direct_head *p = &d->heads[i];
        struct layer_head *h = p->head;
        struct gfx2_surf *s = p->scan;
        if (s->staging)
            return p->access & GFX2_CPU_W ? layer_present(h, &p->take, s->staging, s->staging_pitch) : 0;
        if (((p->access & GFX2_CPU_W) && capture(p)) || layer_repaint(h, &p->take))
            goto lost;
        for (int k = 0; k < 2; ++k)
            if ((p->stopped_layers & (1u << k)) &&
                h->io->display(h->bind_ctx, &h->current[k], &h->res[k], dl_us))
                goto lost;
    }
    return rc;
lost:
    gfx2_adapter_lost(a, 0);
    return rc ? rc : OS32_ERR_IO;
}
