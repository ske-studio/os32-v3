/* Run the product page allocator at handoff. The host supplies the identity
 * mapping and implements the privileged IRQ and page-table operations. */
#include "types.h"
static unsigned int irq_save(void) { return 0; }
static void irq_restore(unsigned int f) { (void)f; }
static void _stop(void) { __builtin_trap(); }
#define IO_H
#include "sys/kern/mm/pgalloc.c"
#include "memory_boot.h"

int platform_boot_staging_in_use(void) { return 0; } /* 普段の起動: 救済の根は無い */

int paging_boot_context(void) { return 1; }
int paging_map_ledger_backing(void) { return 1; }
int paging_verify_identity(u32 first, u32 pages, void *address)
{
    return pages && address == P2V(first * PAGE_SIZE);
}
void kprintf(unsigned char a, const char *f, ...) { (void)a; (void)f; }

int sys_memory_bootstrap_model(struct physmem *model, const struct pgalloc_layout *layout,
                               int (*verify)(u32, u32, void *))
{
    return pgalloc_init_layout(model, layout, verify);
}
int sys_memory_stage_online(void) { return pgalloc_stage_online(); }
int platform_memory_high_hole(u32 i, struct platform_memory_span *out) { (void)i; (void)out; return 0; }

u32 handoff_free_pages(void)
{
    if (!memory_boot_init(12 * KIB)) return 0;
    u32 pages = pgalloc_free_pages();
    u32 first = MEM_BOOT_STAGING_BASE / PAGE_SIZE, count = MEM_BOOT_STAGING_SIZE / PAGE_SIZE, pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, count, first, first + count,
                               LEDGER_BOTTOM_UP, &pfn) || pfn != first ||
        !pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, pfn, count) || pgalloc_free_pages() != pages)
        return 0;
    return pages;
}
u32 paging_boot_identity_end(void) { return PAGING_BOOT_MAP_SIZE / PAGE_SIZE; }
int paging_map_phys(u32 virt, u32 phys, u32 pages, u32 flags)
{
    (void)flags;
    return virt == phys && pages ? 0 : -1;
}
