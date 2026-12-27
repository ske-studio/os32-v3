#include "shell_extent.h"
#include "exec.h"
#include "memmap.h"
#include "pgalloc.h"
#include "kstack_hw.h"

static u32 claimed_pages;

/* 短い exec_heap の残りも予約し、sbrk には貸さない。 */
int shell_extent_layout(u32 text, u32 bss, u32 heap, struct shell_extent *out)
{
    u32 max_size = MEM_DMA_POOL_BASE - MEM_SHELL_LOAD_ADDR;
    if (text > max_size || bss > max_size - text || heap > MEM_SHELL_EXEC_HEAP_SIZE)
        return EXEC_ERR_NOMEM;
    u32 need = PAGE_ALIGN_UP(MEM_SHELL_LOAD_ADDR + text + bss + MEM_SHELL_IMAGE_HEADROOM);
    out->base = need > MEM_SHELL_HEAP_BASE ? need : MEM_SHELL_HEAP_BASE;
    out->shift = out->base - MEM_SHELL_HEAP_BASE;
    out->heap_size = heap ? heap : MEM_SHELL_EXEC_HEAP_SIZE;
    return 0;
}

static void shell_stack_place(u32 g)
{
    if (g == paging_shell_guard) return;
    paging_shell_guard_move(g);
    u32 *stack = P2V(g + PAGE_SIZE);
    for (u32 i = 0; i < MEM_SHELL_STACK_SIZE / sizeof(*stack); i++)
        stack[i] = KSTACK_MARK;
}

int shell_extent_claim(u32 shift)
{
    u32 first = MEM_POOL_BASE / PAGE_SIZE, n = shift / PAGE_SIZE, pfn;
    if (shift > MEM_DMA_POOL_BASE - MEM_POOL_BASE ||
        (n && !pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, n, first, first + n,
                                     LEDGER_BOTTOM_UP, &pfn)))
        return EXEC_ERR_NOMEM;
    claimed_pages = n;
    shell_stack_place(MEM_SHELL_GUARD + shift);
    return 0;
}

void shell_extent_release(void)
{
    shell_stack_place(MEM_SHELL_GUARD);
    if (claimed_pages) {
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, MEM_POOL_BASE / PAGE_SIZE, claimed_pages);
        claimed_pages = 0;
    }
}
