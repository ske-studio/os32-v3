/* HAL v2 GART page table and ownership, HAL_V2_DESIGN §8. */
#include "gfx2_int.h"
#include "kprintf.h"

struct gart_table {
    struct layer_pages mem;
    u32 n, *pfns, *owners;
};
static struct gart_table gart[GFX2_MAX_ADAPTERS];

static int gart_resize(struct gart_table *t, u32 slots)
{
    if (t->n == slots) return 0;
    /* A backend may still hold a pointer into the old table. */
    for (u32 i = 0; i < t->n; i++)
        if (t->pfns[i]) return 0;
    pages_free(&t->mem);
    *t = (struct gart_table){0};
    int rc = pages_alloc(&t->mem, slots * 2 * sizeof(u32));
    if (rc) return rc;
    t->n = slots;
    t->pfns = P2V(t->mem.pfn * MEM_PAGE_SIZE);
    t->owners = t->pfns + slots;
    return 0;
}

/* THROWAWAY (r128-pull): room for the 18-picture queue */
void r128_pull_room(struct gfx2_adapter *a)
{
    u32 i;
    extern u32 pgalloc_free_below(u32 end);
    u32 top = 0, sum = 0, lim = a->be->gart_pfn_limit;
    if (!lim) lim = pgalloc_limit_pfn();
    for (i = 0; i < a->heap.n; i++) {
        if (a->heap.blk[i].used) continue;
        sum += a->heap.blk[i].bytes;
        if (a->heap.blk[i].bytes > top) top = a->heap.blk[i].bytes;
    }
    kprintf(KLOG_ATTR, "PULL free: pages below %u MB %u, all %u, card heap largest %u total %u of %u\n",
            lim >> 8, pgalloc_free_below(lim), pgalloc_free_pages(), top, sum, a->heap.size);
}

int gfx2_gart_alloc(struct gfx2_adapter *a, struct gfx2_surf *s, u32 owner)
{
    u32 n, first, i, allocated = 0, pinned = 0, off;
    int rc;

    if (!s->bytes) return OS32_ERR_INVAL;
    n = s->bytes / MEM_PAGE_SIZE + (s->bytes % MEM_PAGE_SIZE != 0);
    struct gart_table *t = &gart[a->index];
    u32 slots = a->caps.gart_bytes / MEM_PAGE_SIZE;
    if (n > slots) return OS32_ERR_NOSPC;
    rc = gart_resize(t, slots);
    if (rc) return rc;
    if (slots > t->n) slots = t->n;
    if (n > slots) return OS32_ERR_NOSPC;
    u32 *gart_pfns = t->pfns, *gart_owners = t->owners;
    u32 limit = a->be->gart_pfn_limit;
    /* THROWAWAY: pictures (not vertex buffers) come from the top of RAM. */
    u32 high = s->shape != GFX2_SHAPE_BUFFER;
    if (!limit || high) limit = pgalloc_limit_pfn();
    for (first = 0; first <= slots - n; first++) {
        for (i = 0; i < n && !gart_pfns[first + i]; i++) {}
        if (i == n) break;
        first += i;
    }
    if (first > slots - n) return OS32_ERR_NOSPC;
    for (i = 0; i < n; i++) {
        if (!pgalloc_alloc_n_owner(owner, 1, 0, limit,
                                   high ? LEDGER_TOP_DOWN : LEDGER_BOTTOM_UP, &gart_pfns[first + i])) {
            rc = OS32_ERR_NOSPC;
            goto fail;
        }
        allocated++;
    }
    for (i = 0; i < n; i++) {
        if (!pgalloc_pin(gart_pfns[first + i], 1, owner)) {
            rc = OS32_ERR_IO;
            goto fail;
        }
        pinned++;
    }
    kprintf(KLOG_ATTR, "PULL gart pages %u first pfn %x last pfn %x\n", n, gart_pfns[first], gart_pfns[first + n - 1]);
    rc = a->be->gart_bind(a->ctx, &gart_pfns[first], n, &off);
    if (rc) goto fail;
    for (i = 0; i < n; i++) gart_owners[first + i] = owner;
    s->gart_first = first;
    s->gart_n = n;
    s->gart_moved = 0;
    s->gpu_off = off;
    return 0;
fail:
    while (pinned) {
        pinned--;
        pgalloc_unpin(gart_pfns[first + pinned], 1, owner);
    }
    while (allocated) {
        allocated--;
        pgalloc_free_n_owner(owner, gart_pfns[first + allocated], 1);
        gart_pfns[first + allocated] = 0;
    }
    return rc;
}

int gfx2_gart_pfns(const struct gfx2_surf *s, const u32 **pfn, u32 *n)
{
    if (s->pool != GFX2_POOL_GART || !s->gart_n) return OS32_ERR_INVAL;
    *pfn = &gart[s->adapter].pfns[s->gart_first];
    *n = s->gart_n;
    return 0;
}

int gfx2_gart_quarantine(struct gfx2_surf *s)
{
    struct gart_table *t = &gart[s->adapter];
    u32 *gart_pfns = t->pfns, *gart_owners = t->owners;
    u32 i, first = s->gart_first, owner;
    if (!GFX2_QUAR_OWNER) return OS32_ERR_IO;
    if (s->gart_moved == s->gart_n) return 0;
    owner = gart_owners[first + s->gart_moved];
    for (i = s->gart_moved; i < s->gart_n; i++)
        if (!pgalloc_page_owned(gart_pfns[first + i], owner) ||
            !pgalloc_pinned(gart_pfns[first + i])) return OS32_ERR_IO;
    for (i = s->gart_moved; i < s->gart_n; i++) {
        if (!ledger_transfer_pinned(gart_pfns[first + i], 1, owner, GFX2_QUAR_OWNER))
            return OS32_ERR_IO;
        gart_owners[first + i] = GFX2_QUAR_OWNER;
        s->gart_moved++;
    }
    return 0;
}

int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s)
{
    struct gart_table *t = &gart[s->adapter];
    u32 *gart_pfns = t->pfns, *gart_owners = t->owners;
    u32 i, first = s->gart_first;
    u32 release_n = s->state == GFX2_ST_QUAR ? s->gart_moved : s->gart_n;
    if (a->state == GFX2_AD_LOST_HELD) return OS32_ERR_BUSY;
    if (a->be->gart_unbind(a->ctx, s->gpu_off, s->gart_n)) return OS32_ERR_IO;
    for (i = 0; i < s->gart_n; i++) {
        if (i < release_n) {
            pgalloc_unpin(gart_pfns[first + i], 1, gart_owners[first + i]);
            pgalloc_free_n_owner(gart_owners[first + i], gart_pfns[first + i], 1);
        }
        gart_pfns[first + i] = 0;
        gart_owners[first + i] = 0;
    }
    s->gart_first = s->gart_n = s->gart_moved = 0;
    return 0;
}
