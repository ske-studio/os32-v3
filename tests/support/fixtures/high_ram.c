#include "fail.h"
#include "sys/kern/mm/memory_boot.c"

__asm__(".globl __kernel_resident_end, __ledger_fixed_start, __ledger_fixed_end\n"
        "__kernel_resident_end=0x300000\n__ledger_fixed_start=0x200000\n__ledger_fixed_end=0x202000");

static u32 cut;

int platform_memory_high_hole(u32 i, struct platform_memory_span *out)
{
    if (!cut || i > 1) return 0;
    *out = i ? (struct platform_memory_span){cut - 2, cut + 1} :
               (struct platform_memory_span){4096, 4128};
    return 1;
}

void _start(void)
{
    u32 pages;
    physmem_init(&boot_memory);
    FAIL_IF(memory_boot_high_trim(8192) != 8192 ||
            memory_boot_sum_kb(15360, 8192) != 31744, "continuous");
    cut = memory_boot_high_fit(524288, 3840);
    u32 end = memory_boot_high_trim(cut);
    FAIL_IF(!cut || cut >= 524288 || end != cut - 2, "trim");
    FAIL_IF(!memory_boot_add_high(end) ||
            physmem_find(&boot_memory, 4096, 4128, 1, 1, &pages), "exclude");
    FAIL_IF(!physmem_count(&boot_memory, 4096, end, PHYSMEM_RAM, &pages) ||
            pages != end - 4128, "range");
    struct memory_page_input in = {
        .allocator_pages = 3840 + pages,
        .phys_pages = memory_boot_sum_kb(15360, end) / 4,
        .low_end = 3840, .high_end = end
    };
    struct memory_page_counts counts;
    memory_boot_count_pages(&in, &counts);
    FAIL_IF(counts.diff, "accounting");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
