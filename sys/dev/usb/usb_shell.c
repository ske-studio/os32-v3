#include "bootlog.h"
#include "usb_shell.h"
#include "usb_parts.h"
#include "platform_usb_stat.h"
#include "sys/kern/mm/kmalloc.h"
#include "sys/kern/irq/tick_budget.h"
#include "arch_tick_budget.h"
#include "ver_info.h"
#include "io.h"
#include "idle_work.h"
#include "kprintf.h"
#include "console.h"
#include "config.h"
#include "sys/kern/init/sysconfig.h"
#include "kstring.h"
#include <stdarg.h>
#ifdef INPUT_MEASURE_DIAG
#include "sys/kern/kdebug/input_measure_clock.h"
#endif

#ifdef USB_STAT_DIAG
static unsigned stat_count;

void platform_usb_stat_view(struct usb_stat_view *view)
{
    view->hosts = usb_hcd.hc;
    view->count = stat_count;
}
#endif

/* Provisional host model: allow 30 us per HC for completion and port scan. */
#define USB_SCAN_RESERVE_US (USB_HC_SLOTS * 30u)
static u32 scan_reserve_cnt;
static int in_service;
static void (*tick_target)(void);

/* Modules and their format strings live for the entire boot. */
#define USB_LOG_CAPACITY 32u
static struct usb_log_event {
    const char *fmt;
    u32 args[6];
} events[USB_LOG_CAPACITY];
static unsigned head, count;
static int first_tick, scan_pending;
static u32 tick_reach, tick_deny, tick_runs, idle_runs;

static void service_log(const char *fmt, const u32 *args, unsigned n)
{
    if (count == USB_LOG_CAPACITY || n > 6) return;
    struct usb_log_event *event = &events[(head + count) % USB_LOG_CAPACITY];
    for (unsigned i = 0; i < n; i++) event->args[i] = args[i];
    event->fmt = fmt;
    count++;
}

void usbp_log(const char *fmt, ...)
{
    u32 words[16], n = 0;
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p && n < 16; p++) {
        if (*p != '%') continue;
        int width, left; char pad;
        p++;
        char spec = kprintf_spec(&p, &width, &left, &pad);
        if (spec == '%') continue;
        words[n++] = spec == 's' ? (u32)va_arg(ap, const char *) : va_arg(ap, u32);
        if (!*p) break;
    }
    va_end(ap);
    if (in_service) {
        service_log(fmt, words, n);
        return;
    }
    kvprintf(KLOG_ATTR, fmt, words);
    kprintf(KLOG_ATTR, "\n");
}

static int usb_live_log;

static void usb_log_write(const char *buf, u32 len, u8 attr)
{
    if (usb_live_log && !bootlog_is_active() && _irq_enabled()) console_write(buf, len, attr);
    else console_keep(buf, len, attr);
}

#define KPRINTF_WRITE usb_log_write
#define KPRINTF_PRINT(str, attr) usb_log_write(str, kstrlen(str), attr)
#define KPRINTF_PRINT_UTF8 KPRINTF_PRINT
#define KPRINTF_VNAME usb_log_vprintf
#define KPRINTF_NAME usb_log_printf
#include "../../kern/kprintf_format.inc"

static void log_drain_one(void)
{
    u32 flags = irq_save();
    if (!count) {
        irq_restore(flags);
        return;
    }
    struct usb_log_event event = events[head];
    head = (head + 1) % USB_LOG_CAPACITY;
    count--;
    irq_restore(flags);
    usb_log_vprintf(KLOG_ATTR, event.fmt, event.args);
    usb_log_printf(KLOG_ATTR, "\n");
}

void usb_shell_tick_counts(struct usb_tick_counts *out)
{
    u32 flags = irq_save();
    *out = (struct usb_tick_counts){tick_reach, tick_deny, tick_runs, idle_runs};
    irq_restore(flags);
}

/* Include already observed events in the boot snapshot even before idle. */
void usb_shell_flush_boot_log(void)
{
    u32 flags = irq_save();
    unsigned pending = count;
    u32 reach = tick_reach, deny = tick_deny, run = tick_runs, idle = idle_runs;
    irq_restore(flags);
    while (pending--) log_drain_one();
    kprintf(KLOG_ATTR, "[usb] tick reach=%u deny=%u run=%u idle=%u\n",
            reach, deny, run, idle);
}

static void run_service(void (*service)(void))
{
    int saved = in_service;
    in_service = 1;
    service();
    in_service = saved;
}

/* Both callers hold the IRQ mask through the claim and service. The OHCI
 * handler either published isr_pending already or collects after restore. */
static void run_scan(void)
{
    scan_pending = 0;
    if (first_tick) {
        first_tick = 0;
        service_log("[usb] first tick", NULL, 0);
    }
#ifdef INPUT_MEASURE_DIAG
    struct input_measure_stamp stamp = input_measure_start();
#endif
    run_service(tick_target);
#ifdef INPUT_MEASURE_DIAG
    input_measure_finish(stamp, INPUT_MEASURE_USB);
#endif
}

void usbp_service_now(void)
{
    u32 flags = irq_save();
    if (tick_target) run_service(tick_target);
    irq_restore(flags);
    log_drain_one();
}

static void shell_idle(void)
{
    u32 flags = irq_save();
    if (scan_pending && tick_target) {
        idle_runs++;
        run_scan();
    }
    irq_restore(flags);
    log_drain_one();
    while (bootlog_is_active() && count) log_drain_one();
}

static void shell_tick(void)
{
    if (!tick_target) return;
    tick_reach++;
    if (kmalloc_busy) {
        scan_pending = 1;
        return;
    }
    if (!tick_budget_peek(tick_budget_cnt(IRQ0_SLOT_BUDGET_US), scan_reserve_cnt)) {
        tick_deny++;
        scan_pending = 1;
        return;
    }
    tick_runs++;
    run_scan();
}

static int shell_tick_set(void (*service)(void))
{
    if (usbp_tick_attach(shell_tick)) return -USB_E_HC;
    scan_reserve_cnt = arch_tick_budget_cnt(USB_SCAN_RESERVE_US);
    if (idle_work_register(shell_idle))
        kprintf(KLOG_ATTR, "[usb] idle unavailable, budgeted tick only\n");
    first_tick = 1;
    tick_target = service;
    return 0;
}

void *usbp_mem_alloc(u32 bytes) { return kmalloc(bytes); }
void usbp_mem_free(void *p) { kfree(p); }
u32 usbp_irq_save(void) { return irq_save(); }
void usbp_irq_restore(u32 flags) { irq_restore(flags); }

int usb_shell_start(void)
{
    u32 cur = 0, used = 0;
    int active = 0;

    usb_live_log = sysconfig_get_int(SYS_SYSTEM_CFG, "USBDIAG", 0) == 1;
    struct usb_hc ehci;
    u32 ecur = 0;
    if (!usbp_ehci_next(&ecur, &ehci))
        usb_load_ehci();
    /* Quiet every controller before enabling any shared interrupt line. */
    while (used < usb_hcd.hc_max) {
        struct usb_hc *hc = &usb_hcd.hc[used];
        if (usbp_hc_next(&cur, hc)) break;
        const char *stage;
        if (usbp_mmio_map(&hc->pci, 0, &hc->regs)) stage = "BAR map";
        else if (!hc->firmware.valid && ohci_takeover(hc)) {
            usbp_mmio_unmap(&hc->pci, 0);
            stage = "quiesce";
        } else {
            used++;
            continue;
        }
        usbp_log("[usb] %u:%u.%u failed: %s", hc->pci.bus, hc->pci.dev, hc->pci.fn, stage);
    }
    if (!cur) usbp_log("[usb] no OHCI candidate");
    /* Failed starts may retain storage through quarantine or failed detach. */
    for (u32 i = 0; i < used; i++)
        if (!usb_parts_hc_start(&usb_hcd, &usb_hcd.hc[i])) active++;
#ifdef USB_STAT_DIAG
    stat_count = used;
#endif
    if (!active) return 0;
    if (usb_ehcd.ops) {
        struct usb_hc *hc = usb_ehcd.hc;
        hc->pci = ehci.pci;
        if (!usbp_mmio_map(&hc->pci, 0, &hc->regs) &&
            !usb_parts_hc_start(&usb_ehcd, hc)) active++;
    }
    if (shell_tick_set(usb_core.service))
        usbp_log("[usb] tick register failed");
    run_service(usb_core.service);
    return active;
}
