#include "platform_memory.h"
#include "kboot_info.h"
#include "memory.h"
#include "kernel_boot.h"
#define PM_MEMORY_HPT_BYTES 0x00020000UL
#define PM_MEMORY_HPT_LIMIT 0x02000000UL

/* B2 owns reg/available validation; check its admitted extent against mm.
 * Like pc98/memory.c, high probe returns only confirmed high RAM's end PFN.
 * OpenBSD macppc/ofw_machdep.c:136-153 separates reg from available;
 * neither snapshot alone admits additional allocator pages here. */
int pm_memory_validate(const struct pm_kboot_info *info)
{
    if (!info || info->admitted_end != platform_memory_geometry.high_first ||
        info->admitted_end != PM_MEMORY_ADMITTED_END ||
        info->image_first != PM_MEMORY_COMPAT_END ||
        info->image_end <= info->image_first ||
        info->image_end > platform_memory_geometry.legacy_end)
        return 0;
    if (info->hpt_bytes != PM_MEMORY_HPT_BYTES ||
        info->hpt_pa < info->admitted_end ||
        info->hpt_pa > PM_MEMORY_HPT_LIMIT - PM_MEMORY_HPT_BYTES ||
        (info->hpt_pa & (PM_MEMORY_HPT_BYTES - 1)))
        return 0;
    u32 prev = info->admitted_end;
    if (info->hole_count > PM_HIGH_HOLES ||
        (info->high_end && (info->high_end <= prev ||
         info->high_end > platform_memory_geometry.ram_ceiling ||
         info->high_end % MEM_PAGE_SIZE))) return 0;
    int covered = info->hpt_pa >= info->high_end;
    for (u32 i = 0; i < info->hole_count; i++) {
        const struct pm_region *h = &info->hole[i];
        if (h->start < prev || h->start >= info->high_end ||
            !h->size || h->size >= info->high_end - h->start ||
            (h->start | h->size) % MEM_PAGE_SIZE) return 0;
        prev = h->start + h->size;
        if (h->start <= info->hpt_pa && prev >= info->hpt_pa + info->hpt_bytes)
            covered = 1;
    }
    return covered;
}

u32 platform_memory_probe_high(void)
{
    return ppc_boot_info()->high_end / MEM_PAGE_SIZE;
}

int platform_memory_high_hole(u32 i, struct platform_memory_span *out)
{
    const struct pm_kboot_info *info = ppc_boot_info();
    if (i >= info->hole_count) return 0;
    out->first = info->hole[i].start / MEM_PAGE_SIZE;
    out->end = out->first + info->hole[i].size / MEM_PAGE_SIZE;
    return 1;
}
