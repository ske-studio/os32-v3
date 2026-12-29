/* PCI staging uses contiguous RAM above the executable floor. The channel
 * requests page alignment and a full 32-bit address mask. */
#include "command.h"
#include "sys/kern/mm/pgalloc.h"
#include "os32_kapi_shared.h"

static int geforce_dma_alloc(u32 bytes, u32 align, u32 mask,
                             struct gf2_dma_buf *out)
{
    u32 first;
    (void)align;
    (void)mask;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, PAGE_ALIGN_UP(bytes) / PAGE_SIZE,
            MEM_PHYS_EXEC_FLOOR / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &first))
        return OS32_ERR_NOSPC;
    out->pa = first * PAGE_SIZE;
    out->va = P2V(out->pa);
    out->size = bytes;
    return 0;
}

static int geforce_dma_free(struct gf2_dma_buf *buf)
{
    return pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, buf->pa / PAGE_SIZE,
                                PAGE_ALIGN_UP(buf->size) / PAGE_SIZE) ? 0 : OS32_ERR_IO;
}

static void geforce_dma_leak(struct gf2_dma_buf *buf)
{
    /* Keep the pages allocated while the device may still own them. */
    (void)buf;
}

const struct gf2_dma_ops *geforce_dma_ops(void)
{
    static const struct gf2_dma_ops ops = {
        .alloc = geforce_dma_alloc,
        .free = geforce_dma_free,
        .leak = geforce_dma_leak,
    };
    return &ops;
}
