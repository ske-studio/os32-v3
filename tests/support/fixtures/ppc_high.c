#include "fail.h"
#include "sys/platform/powermac/kboot_reserve.c"
#include "sys/platform/powermac/memory.c"

static struct pm_kboot_info info;

const struct pm_kboot_info *ppc_boot_info(void) { return &info; }

void _start(void)
{
    const u32 h = PM_ADMITTED_END, p = PM_KERNEL_PAGE_SIZE;
    const u32 a = h + PM_HPT_BYTES;
    info.ram.count = 2;
    info.ram.v[0] = (struct pm_region){h, PM_HPT_BYTES + 3*p};
    info.ram.v[1] = (struct pm_region){a + 4*p + 1, 6*p};
    info.available.count = 2;
    info.available.v[0] = (struct pm_region){h, PM_HPT_BYTES};
    info.available.v[1] = (struct pm_region){a + 1, 9*p - 2};
    high_plan(&info, h);
    info.admitted_end = h;
    info.image_first = PM_MEMORY_COMPAT_END;
    info.image_end = info.image_first + p;
    info.hpt_pa = h;
    info.hpt_bytes = PM_HPT_BYTES;
    FAIL_IF(!pm_memory_validate(&info), "hpt_coverage");
    FAIL_IF(platform_memory_probe_high() != (a + 8*p) / p, "probe");
    FAIL_IF(info.hole_count != 2 || info.hole[0].start != h ||
            info.hole[0].size != PM_HPT_BYTES + p ||
            info.hole[1].start != a + 3*p || info.hole[1].size != 2*p ||
            info.high_end != a + 8*p, "intersection");
    info.ram.count = 1;
    info.ram.v[0].size = PM_HPT_BYTES + 64*p;
    info.available.count = 19;
    for (u32 i = 1; i < info.available.count; i++)
        info.available.v[i] = (struct pm_region){a + (2*i-1)*p, p};
    high_plan(&info, h);
    FAIL_IF(info.hole_count != 16 || info.high_end != a + 32*p, "full");
    info.available.count = 1;
    high_plan(&info, h);
    FAIL_IF(info.hole_count || info.high_end, "only_hpt");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
