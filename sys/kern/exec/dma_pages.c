#include "redir_access.h"
#include "io.h"
#include "memmap.h"
#include "sys/kern/mm/pgalloc.h"

int dma_pages_resolve(const void *va, u32 len, int to_mem, u32 *pages)
{
    struct caller_access caller;
    u32 addr = (uptr)va;
    u32 page = addr & ~(PAGE_SIZE - 1);
    u32 flags = irq_save();
    int rc = -1;
    if (addr >= MEM_APP_BAND_MAX_TOP || len > MEM_APP_BAND_MAX_TOP - addr)
        goto out;
    if (addr + len > MEM_APP_BAND_BASE && !caller_access_get_user(&caller))
        goto out;
    for (; page < addr + len; page += PAGE_SIZE) {
        u32 pa;
        if (page < MEM_APP_BAND_BASE) {
            pa = V2P((const void *)(uptr)page);
            u32 pfn = pa / PAGE_SIZE;
            if (!pgalloc_range_has_ram(pfn, pfn + 1)) goto out;
        } else if (!caller_access_page(&caller, page, to_mem, &pa)) goto out;
        if (pa >= MEM_SYSTEM_SPACE_BASE && pa < MEM_SYSTEM_SPACE_END) goto out;
        *pages++ = pa;
    }
    rc = 0;
out:
    irq_restore(flags);
    return rc;
}
