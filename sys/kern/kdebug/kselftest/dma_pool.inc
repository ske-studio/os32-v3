/* PCI/PCM の probe 前に実プールで R4 の同居と全ページの返却を確認する。 */
#define DMAP_NIC_BYTES   (16UL * 1024UL)  /* 82557 の CB/RFD ≒16KB (R4) */
#define DMAP_HOLE_BYTES  (8UL * 1024UL)   /* 最悪の並びの前置き */

static int dmap_buf_ok(const struct dma_buf *b, u32 size)
{
    return b->size == size && b->va == P2V(b->pa) &&
           !dma_crosses_64k(b->pa, size) &&
           b->pa < DMA_PHYS_LIMIT && size <= DMA_PHYS_LIMIT - b->pa;
}

static void test_dma_pool(void)
{
    struct dma_buf h1, h2, ring, nic;
    int pre, got_h1, got_h2, got_r, got_n;
    int fit = 1, apart = 1;

    check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:starts empty");

    /* R4 の最悪の並び: PCM リング 16KB + 82557 ≒16KB。前置きは
     * 0 = 空 / 1 = 先頭に 8KB 使用中 / 2 = 先頭に 8KB の穴 (次の 8KB は
     * 使用中)。どの前置きでも 2 本とも入り、重ならず、64KB をまたがず
     * 16MB 未満であること。 */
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
        got_r = (dma_alloc(PCM_RING_BYTES, PCM_POOL_ALIGN, DMA_PHYS_LIMIT,
                           &ring) == 0);
        got_n = (dma_alloc(DMAP_NIC_BYTES, 0, DMA_PHYS_LIMIT, &nic) == 0);
        if (!got_r || !got_n) fit = 0;
        if (got_r && !dmap_buf_ok(&ring, PCM_RING_BYTES)) fit = 0;
        if (got_n && !dmap_buf_ok(&nic, DMAP_NIC_BYTES)) fit = 0;
        if (got_r && got_n && ring.pa < nic.pa + DMAP_NIC_BYTES &&
            nic.pa < ring.pa + PCM_RING_BYTES)
            apart = 0;
        if (got_r) (void)dma_free(&ring);
        if (got_n) (void)dma_free(&nic);
        if (got_h1) (void)dma_free(&h1);
        if (got_h2) (void)dma_free(&h2);
    }
    check(fit, "dmap:R4 worst fits");
    check(apart, "dmap:R4 disjoint");
    check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:R4 all back");
}
