#include "dma_pool.h"
#include "../fm_control/check.h"

unsigned model_if = 1;

int main(void)
{
    struct dma_buf a, b, c, d, x;
    dma_pool_init();
    /* 最初のバンクの残り 8 KiB を飛ばす。 */
    check(dma_alloc(32 * 1024, 0, DMA_PHYS_LIMIT, &a) == 0 &&
          dma_alloc(24 * 1024, 0, DMA_PHYS_LIMIT, &b) == 0 &&
          dma_alloc(16 * 1024, 0, DMA_PHYS_LIMIT, &c) == 0 &&
          c.pa == MEM_DMA_POOL_BASE + DMA_BANK_SIZE, "dmap:skip bank boundary");
    dma_pool_init();
    u32 bad_before = dma_pool_bad_free();
    u32 leak_before = dma_pool_leaked();

    /* 失敗時 *out は不変 (内部の 0 を外へ漏らさない)。 */
    x.pa = 0x5A5A5000UL;
    x.va = &x;
    x.size = 0x77;
    check(dma_alloc(33 * 1024, 0, DMA_PHYS_LIMIT, &x) < 0 &&
          x.pa == 0x5A5A5000UL && x.va == &x && x.size == 0x77, "dmap:fail keeps out");
    /* limit が池の先頭なら、どの候補も上限を越える。 */
    check(dma_alloc(4096, 0, (u32)MEM_DMA_POOL_BASE, &x) < 0 &&
          x.pa == 0x5A5A5000UL && x.va == &x && x.size == 0x77, "dmap:limit refused");
    check(dma_alloc(0, 0, DMA_PHYS_LIMIT, &x) < 0, "dmap:0 bytes refused");

    /* 真ん中を返すと、そこに 8KB が入る。 */
    check(dma_alloc(16 * 1024, 0, DMA_PHYS_LIMIT, &a) == 0 &&
          dma_alloc(16 * 1024, 0, DMA_PHYS_LIMIT, &b) == 0 &&
          dma_alloc(16 * 1024, 0, DMA_PHYS_LIMIT, &c) == 0,
          "dmap:3x16KB fit");
    check(dma_free(&b) == 0, "dmap:free middle");
    check(dma_alloc(8 * 1024, 0, DMA_PHYS_LIMIT, &d) == 0 && d.pa == b.pa,
          "dmap:8KB reuses");

    /* 途中ポインタの解放は数える (装置がまだ書いているかもしれない)。 */
    x = a;
    x.pa += 4096;
    check(dma_free(&x) < 0, "dmap:mid ptr refused");
    check(dma_pool_bad_free() == bad_before + 1, "dmap:bad free cnt");

    /* LEAKED は二度と配らない。 */
    check(dma_mark_leaked(&c) == 0, "dmap:mark_leaked ok");
    check(dma_pool_leaked() == leak_before + 1, "dmap:leak cnt");
    check(dma_free(&c) < 0, "dmap:leaked no free");

    check(dma_free(&a) == 0 && dma_free(&d) == 0, "dmap:free live spans");
    check(dma_pool_free_pages() == DMA_POOL_PAGES - c.size / MEM_PAGE_SIZE,
          "dmap:leaked pages retained");
    /* Fill the remaining whole spans, then only c could satisfy another request. */
    for (u32 free = dma_pool_free_pages(); free >= c.size / MEM_PAGE_SIZE;
         free -= c.size / MEM_PAGE_SIZE) {
        check(dma_alloc(c.size, 0, DMA_PHYS_LIMIT, &x) == 0 &&
              (x.pa + x.size <= c.pa || c.pa + c.size <= x.pa), "dmap:leaked reused");
    }
    check(dma_alloc(c.size, 0, DMA_PHYS_LIMIT, &x) == DMA_POOL_ERR_NOSPC,
          "dmap:leaked reused");
    dma_pool_init();
    check(dma_pool_free_pages() == DMA_POOL_PAGES, "dmap:empty again");
    return 0;
}
