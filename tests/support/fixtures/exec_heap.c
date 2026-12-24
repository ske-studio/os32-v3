#include "fail.h"
#include "exec_heap.h"
#include "pgalloc.h"

volatile u32 kctx_irq_depth, kctx_exc_depth;
static u8 heap[MEM_SHELL_EXEC_HEAP_SIZE] __attribute__((aligned(16)));
static u8 pages[1024 * 1024] __attribute__((aligned(MEM_PAGE_SIZE)));
static u32 available = sizeof(pages) / MEM_PAGE_SIZE;

void kprintf(u8 attr, const char *fmt, ...) {}

u32 pgalloc_alloc_phys(u32 owner, int n)
{
    FAIL_IF(owner != LEDGER_OWNER_KERNEL || n <= 0, "page request");
    if (n > available) return 0;
    available -= n;
    return (u32)pages;
}

int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    FAIL_IF(owner != LEDGER_OWNER_KERNEL || pfn != (u32)pages / MEM_PAGE_SIZE,
            "page return");
    available += n;
    return 0;
}

int probe(void)
{
    exec_heap_init_at((u32)heap, sizeof(heap));
    void *small = exec_heap_alloc(128 * 1024);
    FAIL_IF((u32)small - (u32)heap >= sizeof(heap) || available != 256, "fixed heap");
    FAIL_IF(exec_heap_alloc(~0u) || exec_heap_alloc(sizeof(pages) + 1), "oversize");
    void *loan = exec_heap_alloc(sizeof(heap));
    FAIL_IF(loan != pages || available != 192 || exec_heap_alloc(sizeof(heap)), "one loan");
    exec_heap_free(small);
    FAIL_IF(exec_heap_used() || available != 192, "independent heap");
    exec_heap_free(loan);
    loan = exec_heap_alloc(sizeof(pages));
    FAIL_IF(loan != pages || available, "reuse");
    exec_heap_free(loan);
    FAIL_IF(available != 256, "free pages");
    return 0;
}
