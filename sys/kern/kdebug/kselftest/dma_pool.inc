/* PCI/PCM の probe 前に実プールで R4 の同居と全ページの返却を確認する。 */
#include "e82557_dma_layout.h"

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
    /* 起動順に LAN、全 OHCI、GeForce、最後に再生時の PCM。 */
    enum { gf = 2 + PC98_USB_HCS * USB_HC_DMA_MAX, pcm = gf + 1 };
    struct dma_buf buffers[pcm + 1];
    unsigned count = 0;
    int fit = 1, apart = 1;

    check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:starts empty");
    for (; count <= pcm; count++) {
        u32 size = MEM_PAGE_SIZE;  /* OHCI と GeForce は 1 枚ずつ */
        if (count == 0) size = E82557_DMA0_PAGES * MEM_PAGE_SIZE;
        if (count == 1) size = E82557_DMA1_PAGES * MEM_PAGE_SIZE;
        if (count == pcm) size = PCM_RING_BYTES;
        struct dma_buf *buf = &buffers[count];
        if (dma_alloc(size, count == pcm ? PCM_POOL_ALIGN : 0,
                      DMA_PHYS_LIMIT, buf)) {
            fit = 0;
            break;
        }
        if (!dmap_buf_ok(buf, size)) fit = 0;
        for (unsigned i = 0; i < count; i++)
            if (!dmap_disjoint(&buffers[i], buf)) apart = 0;
    }
    while (count) (void)dma_free(&buffers[--count]);
    check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:R4 all back");
    check(fit, "dmap:R4 worst fits");
    check(apart, "dmap:R4 disjoint");
}
