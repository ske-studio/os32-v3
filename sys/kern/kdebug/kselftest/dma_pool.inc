/* PCI/PCM の probe 前に実プールで R4 の同居と全ページの返却を確認する。 */
#include "e82557_dma_layout.h"
#define DMAP_HOLE_BYTES  (8UL * 1024UL)   /* 最悪の並びの前置き */

static int dmap_buf_ok(const struct dma_buf *b, u32 size)
{
    return b->size == size && b->va == P2V(b->pa) &&
           !dma_crosses_64k(b->pa, size) &&
           b->pa < DMA_PHYS_LIMIT && size <= DMA_PHYS_LIMIT - b->pa;
}

static int dmap_disjoint(const struct dma_buf *a, const struct dma_buf *b)
{
    return a->pa + a->size <= b->pa || b->pa + b->size <= a->pa;
}

static void test_dma_pool(void)
{
    /* LAN_BULK §6 H2 / R4: PCM, then the large and small LAN requests. */
    const u32 sizes[] = {PCM_RING_BYTES, E82557_DMA0_PAGES * MEM_PAGE_SIZE,
                         E82557_DMA1_PAGES * MEM_PAGE_SIZE};
    struct dma_buf h1, h2, buffers[3];
    int pre, got_h1, got_h2;
    int fit = 1, apart = 1;

    check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:starts empty");

    for (pre = 0; pre < 3; pre++) {
        got_h1 = got_h2 = 0;
        if (pre >= 1) {
            got_h1 = (dma_alloc(DMAP_HOLE_BYTES, 0, DMA_PHYS_LIMIT, &h1) == 0);
            if (!got_h1) fit = 0;
        }
        if (pre == 2) {
            got_h2 = (dma_alloc(DMAP_HOLE_BYTES, 0, DMA_PHYS_LIMIT, &h2) == 0);
            if (!got_h2) fit = 0;
            if (got_h1) {
                if (dma_free(&h1) == 0) got_h1 = 0;
                else fit = 0;
            }
        }
        unsigned count = 0;
        for (; count < 3; count++) {
            struct dma_buf *buf = &buffers[count];
            if (dma_alloc(sizes[count], count ? 0 : PCM_POOL_ALIGN,
                          DMA_PHYS_LIMIT, buf)) {
                fit = 0;
                break;
            }
            if (!dmap_buf_ok(buf, sizes[count])) fit = 0;
            if ((got_h1 && !dmap_disjoint(&h1, buf)) ||
                (got_h2 && !dmap_disjoint(&h2, buf))) apart = 0;
            for (unsigned i = 0; i < count; i++)
                if (!dmap_disjoint(&buffers[i], buf)) apart = 0;
        }
        while (count) (void)dma_free(&buffers[--count]);
        if (got_h1) (void)dma_free(&h1);
        if (got_h2) (void)dma_free(&h2);
        check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:R4 all back");
    }
    check(fit, "dmap:R4 worst fits");
    check(apart, "dmap:R4 disjoint");
}
