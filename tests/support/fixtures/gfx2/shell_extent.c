#include "types.h"
static unsigned int irq_save(void) { return 0; }
static void irq_restore(unsigned int f) { (void)f; }
static void _stop(void) { for (;;) {} }
#define IO_H
#include "sys/kern/mm/pgalloc.c"
#include "pgalloc_host_fixture.h"
int paging_boot_context(void) { return 1; }
void kprintf(unsigned char a, const char *f, ...) { (void)a; (void)f; }
#include "../fail.h"
#include "shell_extent.h"
#include "exec.h"

/* Back both stack positions for the real fill loop. */
u8 stacks[MEM_SHELL_STACK_SIZE + 0x3000] __attribute__((section(".stacks")));
u32 paging_shell_guard = MEM_SHELL_GUARD;
int paging_shell_guard_move(u32 va)
{
    paging_shell_guard = va;
    return 0;
}

static void check_order(u32 kb, u32 expected)
{
    u32 pfn;
    initialized = 0;
    host_pool_boot_ws(kb, 0x7e0, 0x800);
    FAIL_IF(!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 1, 0x500, limit_pfn,
                                   LEDGER_BOTTOM_UP, &pfn) || pfn != expected,
            "shell reserve order");
}

void _start(void)
{
    struct shell_extent se;
    u32 pfn;
    check_order(16384, 0x800);
    check_order(8192, 0x7df);
    u32 before = pgalloc_free_pages();
    FAIL_IF(shell_extent_layout(600 * 1024, 60 * 1024, 0, &se) || se.shift ||
            se.base != 0x4b5000 || se.heap_size != 256 * 1024 ||
            shell_extent_claim(se.shift) || pgalloc_free_pages() != before,
            "default shell");
    shell_extent_release();
    FAIL_IF(shell_extent_layout(600 * 1024, 60 * 1024 + 1, 0, &se) ||
            se.shift != 0x1000 || se.base != 0x4b6000, "shell boundary");
    FAIL_IF(shell_extent_claim(0x3000) || paging_shell_guard != MEM_SHELL_GUARD + 0x3000 ||
            pgalloc_free_pages() != before - 3, "shell claim");
    for (u32 p = 0x500; p < 0x503; p++)
        FAIL_IF(!pgalloc_page_owned(p, LEDGER_OWNER_KERNEL), "shell owner");
    shell_extent_release();
    FAIL_IF(pgalloc_free_pages() != before || paging_shell_guard != MEM_SHELL_GUARD,
            "shell release");
    FAIL_IF(!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 1, 0x501, 0x502,
                                   LEDGER_BOTTOM_UP, &pfn), "occupy shell page");
    FAIL_IF(shell_extent_claim(0x3000) != EXEC_ERR_NOMEM ||
            pgalloc_free_pages() != before - 1 || paging_shell_guard != MEM_SHELL_GUARD,
            "blocked shell");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
    for (;;) {}
}
