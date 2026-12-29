#include "clock_service.h"
#include "kboot_info.h"
#include "via_window.h"
#include "sys/dev/macintosh/via.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "kprintf.h"

static int ready;
u32 ppc_irq_save(void) { return 0; }
void ppc_irq_restore(u32 flags) {}

const struct pm_kboot_info *ppc_boot_info(void)
{
    static const struct pm_kboot_info info = {.via.kind = PM_VIA_PMU};
    return &info;
}
const struct pm_via_window *pm_via_window(void)
{
    static const struct pm_via_window window;
    return &window;
}
int via_prepare(struct via_controller *v) { return !ready || v->kind != VIA_PMU; }
int via_read_rtc(struct via_controller *v, u32 *seconds)
{
    *seconds = 86400;
    return 0;
}
static u32 written;
int via_write_rtc(struct via_controller *v, u32 seconds) { written = seconds; return 0; }
void kprintf(u8 attr, const char *format, ...) {}

void _start(void)
{
    ClockDate date;
    pm_via_prepare();
    clock_read_date(&date);
    int failed = date.year != 0 || date.month != 0;
    ready = 1;
    pm_via_prepare();
    clock_read_date(&date);
    failed |= clock_cpu_measured();
    failed |=  date.year != 1904 || date.month != 1 || date.day != 2;
    clock_write_date(&(ClockDate){ .year = 2026, .month = 12, .day = 21, .wday = 1, .hour = 16, .min = 11, .sec = 36 });
    failed |= written != 3880714296u;
    register int status __asm__("r3") = failed;
    register int call __asm__("r0") = 1;
    __asm__ volatile("sc" :: "r"(status), "r"(call) : "memory");
    __builtin_unreachable();
}
