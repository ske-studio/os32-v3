#include <stdio.h>
#include "memmap.h"
#include "sys/dev/dma/dma8237.h"

unsigned model_if = 1;
static unsigned reads, writes, status_reads, mode_writes;
void outp(unsigned port, unsigned value) {
    ++writes;
    if (port == DMA8237_MODE) ++mode_writes;
}
unsigned inp(unsigned port) {
    ++reads;
    if (port == DMA8237_STATUS) ++status_reads;
    return 0;
}

void kprintf(u8 attr, const char *fmt, ...) {}

static int setup_bounds(const void *owner)
{
    const u32 cross = (MEM_DMA_POOL_BASE & ~(DMA_BANK_SIZE - 1)) + DMA_BANK_SIZE - 0x1000;
    const struct { unsigned ch; u32 pa, bytes; } invalid[] = {
        {DMA_CHAN_COUNT, MEM_DMA_POOL_BASE, 512},
        {2, MEM_DMA_POOL_BASE, 0},
        {3, cross, 0x4000},
        {3, DMA_PHYS_LIMIT, 512},
    };
    for (unsigned ch = 2; ch <= 3; ++ch) {
        if (dma_chan_acquire(ch, owner)) return 1;
        dma_chan_mask(ch, owner);
        reads = writes = status_reads = mode_writes = 0;
        if (dma_chan_setup(ch, owner, MEM_DMA_POOL_BASE, 512, DMA_DIR_TO_MEM,
                           DMA_MODE_SINGLE) || !status_reads || !mode_writes) {
            fprintf(stderr, "valid DMA setup on ch %u\n", ch);
            return 1;
        }
    }
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        reads = writes = 0;
        int rc = dma_chan_setup(invalid[i].ch, owner, invalid[i].pa, invalid[i].bytes,
                                DMA_DIR_TO_MEM, DMA_MODE_SINGLE);
        if (rc != DMA_ERR_ARG || reads || writes) {
            fprintf(stderr, "invalid DMA setup ch %u bytes %u: rc %d, reads %u writes %u\n",
                    invalid[i].ch, (unsigned)invalid[i].bytes, rc, reads, writes);
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    char pcm, other;
    dma8237_init();
    if (setup_bounds(&pcm)) return 1;
    writes = 0;
    if (dma_chan_acquire(1, &pcm)) return 1;
    dma_chan_mask(1, &other);
    dma_chan_unmask(1, &other);
    if (writes) {
        fprintf(stderr, "other owner mask\n");
        return 1;
    }
    dma_chan_mask(1, &pcm);
    if (!dma_chan_acquire(1, &other) ||
        !dma_chan_release(1, &other) || !dma_chan_quarantine(1, &other) ||
        dma_chan_release(1, &pcm) || dma_chan_acquire(1, &other) ||
        dma_chan_setup(1, &other, 0x10000, 512, DMA_DIR_TO_MEM, DMA_MODE_SINGLE) != DMA_ERR_STATE ||
        dma_chan_quarantine(1, &other) || !dma_chan_release(1, &other) ||
        !dma_chan_acquire(1, &pcm)) {
        fprintf(stderr, "DMA quarantine ownership\n");
        return 1;
    }
    return 0;
}
