#include "usb_platform.h"

static u32 recycled, usb_pages, rings_ready, usb_ready;

static void check_mapping(u32 pa, int uncached)
{
    u32 mask = PTE_FRAME_MASK | PAGE_RW | PTE_USER | PTE_PCD | PTE_PWT;
    if ((paging_pte_raw(pa) & mask) != (pa | PAGE_RW | (uncached ? PTE_PCD : 0)))
        kboot_stop(pa < 0x800000 ? "probe_usb_pte" : "probe_gem_pte");
}

static void check_reservation(void)
{
    for (u32 p = 0x7f0; p < 0x860; p++) {
        u32 unused;
        int owned = 0;
        if (p < 0x800) {
            for (u32 i = 0; i < ledger_region_count; i++) {
                const struct ledger_region *r = &ledger_regions[i];
                if (r->first <= p && p < r->end && r->type == LEDGER_R_DMA &&
                    r->owner == LEDGER_OWNER_KERNEL && (r->flags & LEDGER_RF_PERMANENT))
                    owned = 1;
            }
        } else owned = pgalloc_page_owned(p, LEDGER_OWNER_BOOT);
        if (!owned || pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, 1, p, p+1, LEDGER_BOTTOM_UP, &unused))
            kboot_stop("probe_owner");
        check_mapping(p * PAGE_SIZE, 0);
    }
    kprintf(7, "DMA reserved\r\n");
}

void probe_span(const char *name, u32 first, u32 pages, u32 bytes)
{
    if (!pages || pages != (bytes + PAGE_SIZE - 1) / PAGE_SIZE ||
        (first < 0x860 && first + pages > 0x7f0)) kboot_stop("probe_span");
    for (u32 i = 0; i < pages; i++)
        if (!pgalloc_page_owned(first+i, LEDGER_OWNER_BOOT)) kboot_stop("probe_span_owner");
    kprintf(7, "DMA %s pfn=%u pages=%u bytes=%u\r\n", name, first, pages, bytes);
}

static void recycle_usb(void)
{
    struct usb_dma d;
    if (usbp_dma_alloc(PAGE_SIZE, PAGE_SIZE, &d)) kboot_stop("probe_alloc");
    recycled = V2P(d.va);
    if (recycled != 0x7f0000) kboot_stop("probe_base");
    check_mapping(recycled, 1);
    for (u32 i = 0; i < PAGE_SIZE; i++) ((volatile u8 *)d.va)[i] = 0xaa;
    if (usbp_dma_free(&d)) kboot_stop("probe_free");
    check_mapping(recycled, 1);
}

void probe_usb(void *va)
{
    u32 pa = V2P(va);
    if (pa != recycled + usb_pages * PAGE_SIZE || pa >= 0x800000) kboot_stop("probe_reuse");
    check_mapping(pa, 1);
    for (u32 i = 0; i < PAGE_SIZE; i++)
        if (((volatile u8 *)va)[i]) kboot_stop("probe_usb_zero");
    usb_pages++;
}

/* QEMU's two half-reset waits can outlast the initial LAN poll window.
 * Check the mappings when the second of the two devices is ready. */
static void check_mappings(void)
{
    if (!rings_ready || !usb_ready) return;
    for (u32 p = 0x7f0; p < 0x860; p++)
        check_mapping(p * PAGE_SIZE, p < 0x800 ? p < 0x7f0 + usb_pages : p < 0x810);
    kprintf(7, "DMA running\r\n");
}

static void check_running(int lan)
{
    if (!lan || usb_pages != 2) kboot_stop("probe_start");
    usb_ready = 1;
    check_mappings();
}

void probe_rings(volatile u8 *base, int prepare)
{
    if (V2P(base) != 0x800000) kboot_stop("probe_ring_base");
    for (u32 i = 0; i < GEM_TX_RING_COUNT * GEM_DESC_SIZE; i++) {
        if (prepare) base[i] = 0xaa;
        else if (base[i]) kboot_stop("probe_ring_zero");
    }
    for (u32 i = 0; i < GEM_RX_RING_COUNT * GEM_DESC_SIZE; i++) {
        if (prepare) base[GEM_POOL_RX_RING+i] = 0xaa;
        else if (i >= GEM_RX_PUBLISHED * GEM_DESC_SIZE && base[GEM_POOL_RX_RING+i])
            kboot_stop("probe_ring_zero");
    }
    rings_ready = !prepare;
    check_mappings();
}
