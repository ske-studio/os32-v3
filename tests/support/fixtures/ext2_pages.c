/* Kernel pages for the private workspace of 4 KiB ext2 mounts. */
#include "pgalloc.h"

int pages_fail;
unsigned pages_used;
static u8 arena[4][32 * MEM_PAGE_SIZE] __attribute__((aligned(MEM_PAGE_SIZE)));
static int held[4];

u32 pgalloc_alloc_phys(u32 owner, int n)
{
    if (owner != LEDGER_OWNER_KERNEL || n > 32) __builtin_trap();
    for (int i = 0; !pages_fail && i < 4; i++) {
        if (held[i]) continue;
        held[i] = n;
        pages_used += n;
        for (u32 k = 0; k < sizeof(arena[i]); k++) arena[i][k] = 0xa5;
        return V2P(arena[i]);
    }
    return 0;
}

int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    for (int i = 0; i < 4; i++) {
        if (owner != LEDGER_OWNER_KERNEL || pfn != V2P(arena[i]) / MEM_PAGE_SIZE || held[i] != n) continue;
        held[i] = 0;
        pages_used -= n;
        return 1;
    }
    __builtin_trap();
}
