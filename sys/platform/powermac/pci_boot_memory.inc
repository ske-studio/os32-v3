#include "sys/kern/mm/dma_pool.h"

void ppc_dcbf_line(void *);

/* DMA must be quiescent before the allocator claims firmware memory. */
static void pci_boot_memory(const struct pm_kboot_info *info, const struct ppc_boot_devices *dev)
{
    if (info->pci.gmac_known) {
        struct pm_pci pci = {info->gmac.bus_first, info->gmac.bus_last, info->gmac.bdf,
                             pm_bridge_lookup(info->gmac.root_node)};
        if (info->gmac_rc || !dev->gmac_ready || !pci.bridge ||
            pm_gmac_quiesce_setup_rh(&info->gmac, &pci, dev->clock_va) ||
            pm_gmac_early_quiesce() < 0) kboot_stop("gmac_quiesce");
    }
    for (unsigned i = 0; i < info->pci.bridges; i++) {
        const struct pm_of_bridge *b = &info->pci.bridge[i];
        if (b->parent >= 0 || !b->supported) continue;
        struct pm_pci pci = {b->first, b->last, 0, pm_bridge_lookup(b->id)};
        pm_pci_boot(&pci, 0);
        break;
    }
    if (!memory_boot_init(KBOOT_MEM_KB)) kboot_stop("memory_boot_init");
    for (u32 p = info->hpt_pa / PAGE_SIZE; p < (info->hpt_pa + info->hpt_bytes) / PAGE_SIZE; p++)
        if (pgalloc_audit_ram(p)) kboot_stop("hpt_in_ram");

    _Static_assert(GEM_POOL_SIZE % PAGE_SIZE == 0, "GEM whole pages");
    _Static_assert(PM_GEM_POOL_END(GEM_POOL_SIZE) <= MEM_PHYS_WORKSPACE_FLOOR, "GEM workspace");
    _Static_assert(PM_GEM_POOL_END(GEM_POOL_SIZE) <= PM_USB_DMA_WINDOW, "UniNorth DMA window");
    if (!memory_boot_dma_available()) kboot_stop("usb_dma_unavailable");
    if (!paging_verify_identity(MEM_DMA_POOL_BASE / PAGE_SIZE, DMA_POOL_PAGES, P2V(MEM_DMA_POOL_BASE)))
        kboot_stop("usb_dma_mapping");
    dma_pool_init();
    u8 *pool = P2V(MEM_DMA_POOL_BASE);
    for (u32 off = 0; off < MEM_DMA_POOL_SIZE; off += PPC_CACHE_LINE)
        ppc_dcbf_line(pool + off);
    __asm__ volatile("sync" ::: "memory");
    if (paging_map_phys(MEM_DMA_POOL_BASE, MEM_DMA_POOL_BASE, DMA_POOL_PAGES, PAGE_RW | PTE_PCD))
        kboot_stop("usb_dma_mapping");

    const u32 first = PM_GEM_POOL_BASE / PAGE_SIZE;
    const u32 n = GEM_POOL_SIZE / PAGE_SIZE;
    u32 pfn;
    int reserved = pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, n, first, first + n,
                                         LEDGER_BOTTOM_UP, &pfn);
    if (!reserved || pfn != first) kboot_stop("gem_dma_reserve");
}
