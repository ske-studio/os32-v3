#include "ppc_oea.h"
#include "platform_sys.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "sys/dev/macintosh/via.h"
#include "io.h"
#include "clock_service.h"
#include "os_time.h"
#include "kboot_info.h"
#include "kprintf.h"
#include "via_window.h"

static struct via_controller controller;
static int boot_error = PM_VIA_NOT_READY;

static u8 via_read(void *cookie, u32 offset)
{
    u8 value = ((volatile u8 *)cookie)[offset];
    __asm__ volatile("eieio" ::: "memory");
    return value;
}

static void via_write(void *cookie, u32 offset, u8 value)
{
    ((volatile u8 *)cookie)[offset] = value;
    __asm__ volatile("eieio" ::: "memory");
}

static unsigned long long via_tb(void *cookie)
{
    (void)cookie;
    return ppc_read_tb64();
}

enum {
    MAC_RTC_EPOCH_YEAR = 1904, MAC_RTC_EPOCH_WEEKDAY = 5, /* Friday */
};

static void pm_rtc_date(ClockDate *date)
{
    u32 seconds;
    *date = (ClockDate){0};
    if (via_read_rtc(&controller, &seconds))
        return;

    os_seconds_to_date(seconds, MAC_RTC_EPOCH_YEAR, MAC_RTC_EPOCH_WEEKDAY, date);
}

#define MAC_RTC_UNIX_OFFSET 2082844800u
static void pm_rtc_write(const ClockDate *date)
{
    (void)via_write_rtc(&controller, datetime_to_epoch(date->year, date->month, date->day,
        date->hour, date->min, date->sec) + MAC_RTC_UNIX_OFFSET);
}

static const ClockOps pm_rtc_clock = {
    .read_date = pm_rtc_date, .write_date = pm_rtc_write,
};

void pm_via_prepare(void)
{
    const struct pm_kboot_info *info = ppc_boot_info();
    const struct pm_via_window *window = pm_via_window();
    enum via_kind kind = info->via.kind == PM_VIA_PMU ? VIA_PMU :
                         info->via.kind == PM_VIA_CUDA ? VIA_CUDA : VIA_NONE;
    const char *name = kind == VIA_PMU ? "pmu" : kind == VIA_CUDA ? "cuda" : "none";
    controller = (struct via_controller){
        .kind = kind,
        .io = { (void *)window->va, via_read, via_write, via_tb, info->tb_hz },
    };
    boot_error = window->rc;
    if (!boot_error) boot_error = via_prepare(&controller);
    if (!boot_error)
        clock_register(&pm_rtc_clock);
    if (boot_error)
        kprintf(KLOG_ATTR, "[via] kind=%s pa=%08x va=%08x rc=%d compatible=%s\n",
                name, info->via.pa, window->va, boot_error, info->via.compatible);
    else
        kprintf(KLOG_ATTR, "[via] kind=%s pa=%08x va=%08x rc=ok compatible=%s\n",
                name, info->via.pa, window->va, info->via.compatible);
}

void platform_reset(void)
{
    _disable();
    int rc = boot_error ? boot_error : via_restart(&controller);
    if (!rc) return;
    kprintf(KLOG_ATTR, "[via] reset rc=%d\n", rc);
}
