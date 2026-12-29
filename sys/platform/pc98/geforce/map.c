/* Boot creates the shared page tables. After reservation, only open
 * leased ranges in those tables, including BAR1 views and BAR2. */
#include "platform_gf.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/kern/mm/paging.h"
#include "memmap.h"

int gfp_map(u32 phys, u32 bytes, volatile u8 **va)
{
    struct geforce_platform *p = geforce_platform_get();
    if (!p || !va || !bytes || ((phys | bytes) & (PAGE_SIZE - 1))) return -1;
    u32 pages = bytes / PAGE_SIZE;
    if (!p->reserve()) {
        if (paging_map_phys(phys, phys, pages, PAGE_RW | PTE_PCD)) return -1;
    } else {
        u32 owner, rid, first = phys / PAGE_SIZE;
        if (geforce_resource_lookup(phys, bytes, &owner, &rid) ||
            paging_device_map(owner, rid, first, first + pages)) return -1;
    }
    *va = P2V_IO(phys);
    return 0;
}

int gfp_unmap(volatile u8 *ptr, u32 bytes)
{
    u32 base = V2P(ptr);
    u32 resource_owner, rid;
    if (!bytes || ((base | bytes) & (PAGE_SIZE - 1)) ||
        geforce_resource_lookup(base, bytes, &resource_owner, &rid))
        return -1;
    u32 first = base / PAGE_SIZE;
    return paging_device_unmap(resource_owner, rid, first, first + bytes / PAGE_SIZE);
}
