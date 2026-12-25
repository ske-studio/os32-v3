#ifdef INPUT_MEASURE_DIAG
#include "sys/kern/kdebug/input_measure_clock.h"
#endif
#include "usb_resident.h"
#include "sys/dev/usb/usb_parts.h"
#include "sys/kern/mm/dma_pool.h"
#include "sys/kern/mm/kmalloc.h"
#include "sys/hal/input/in2_int.h"
#include <stdarg.h>
#include "platform_usb_stat.h"
#include "usb_probe.h"
#include "kprintf.h"
#include "idle_work.h"
#include "platform_ver.h"
#include "io.h"
#include "sys/dev/pci/pci.h"
#include "sys/kern/irq/irq.h"

#include "sys/kern/irq/tick.h"
#include "tick_order.h"
#include "sys/kern/irq/tick_budget.h"

#include "arch_tick_budget.h"

/* Provisional host model: allow 30 us per HC for completion and port scan. */
#define USB_SCAN_RESERVE_US (PC98_USB_HCS * 30u)
static u32 scan_reserve_cnt;
static int in_service;
static void (*tick_target)(void);
#ifdef USB_STAT_DIAG
static const struct usb_hc *stat_hosts;
static unsigned stat_count;

void platform_usb_stat_view(struct usb_stat_view *view)
{
    if (tick_target) {
        view->hosts = stat_hosts;
        view->count = stat_count;
    }
}
#endif

/* The module stays loaded for the boot. Its
 * format strings are literals. Service diagnostics use at most six numeric
 * arguments, and producers run with interrupts masked on this machine. */
#define USB_LOG_CAPACITY 32u
static struct usb_log_event {
    const char *fmt;
    u32 args[6];
} events[USB_LOG_CAPACITY];
static unsigned head, count;
static int first_tick, scan_pending;
static u32 tick_reach, tick_deny, tick_runs, idle_runs;

static void print_line(const char *fmt, const u32 *args)
{
    pc98_usb_tick_vprintf(KLOG_ATTR, fmt, args);
    pc98_usb_tick_vprintf(KLOG_ATTR, "\n", NULL);
}

static void pc98_usb_service_log(const char *fmt, const u32 *args)
{
    if (!tick_target) {
        print_line(fmt, args);
        return;
    }
    if (count == USB_LOG_CAPACITY) return;
    struct usb_log_event *event = &events[(head + count) % USB_LOG_CAPACITY];
    unsigned n = 0;
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') continue;
        if (p[1] == '%') { p++; continue; }
        if (n == sizeof(event->args) / sizeof(event->args[0])) return;
        event->args[n] = args[n];
        n++;
    }
    event->fmt = fmt;
    count++;
}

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
    print_line(event.fmt, event.args);
}

void pc98_usb_tick_counts(struct usb_tick_counts *out)
{
    u32 flags = irq_save();
    *out = (struct usb_tick_counts){tick_reach, tick_deny, tick_runs, idle_runs};
    irq_restore(flags);
}

/* Include already observed events in the boot snapshot even before idle. */
void pc98_usb_flush_boot_log(void)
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
        pc98_usb_service_log("[usb] first tick", NULL);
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

static void usb_idle(void)
{
    u32 flags = irq_save();
    if (scan_pending && tick_target) {
        idle_runs++;
        run_scan();
    }
    irq_restore(flags);
    log_drain_one();
}

static void usb_tick(void)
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

static int usb_resident_tick_set(void (*service)(void))
{
    if (tick_register(PC98_TICK_USB, usb_tick)) return -USB_E_HC;
    scan_reserve_cnt = arch_tick_budget_cnt(USB_SCAN_RESERVE_US);
    if (idle_work_register(usb_idle))
        kprintf(KLOG_ATTR, "[usb] idle unavailable, budgeted tick only\n");
    first_tick = 1;
    tick_target = service;
    return 0;
}

static struct usb_irq_slot {
    const struct usb_pci_fn *pci;
    int (*isr)(void *);
    void *arg;
} slots[PC98_USB_HCS];

static int dispatch(unsigned irq, void *arg)
{
    struct usb_irq_slot *s = arg;
    (void)irq;
    return s->isr(s->arg) == USBP_IRQ_HANDLED ? IRQ_HANDLED : IRQ_NONE;
}

int usbp_irq_attach(const struct usb_pci_fn *f, int (*isr)(void *), void *arg)
{
    struct usb_irq_slot *slot = NULL;
    for (unsigned i = 0; i < PC98_USB_HCS; i++) {
        if (slots[i].isr && slots[i].pci == f) return -1;
        if (!slots[i].isr) slot = &slots[i];
    }
    if (!slot || !isr) return -1;
    *slot = (struct usb_irq_slot){f, isr, arg};
    if (!irq_register(f->irq, dispatch, slot, IRQ_F_SHARED)) return 0;
    slot->isr = NULL;
    return -1;
}

void usbp_irq_detach(const struct usb_pci_fn *f)
{
    for (unsigned i = 0; i < PC98_USB_HCS; i++) {
        struct usb_irq_slot *s = &slots[i];
        if (!s->isr || s->pci != f) continue;
        if (!irq_unregister(f->irq, dispatch, s)) s->isr = NULL;
        return;
    }
}

void pc98_usb_resident_start(void)
{
    struct pci_dev dev;
    unsigned used = 0;
    int active = 0;
    for (u32 i = 0; used < usb_hcd.hc_max && !pci_get(i, &dev); i++) {
        struct usb_hc *hc = &usb_hcd.hc[used];
        if (!pc98_usb_is_ohci(&dev)) continue;
        const char *stage = NULL;
        if (!pc98_usb_ohci_quiet(i, &hc->firmware)) stage = "quiesce";
        else if (pc98_usb_ohci_function(&dev, &hc->pci)) stage = "PCI/BAR";
        else if (usbp_mmio_map(&hc->pci, 0, &hc->regs)) stage = "BAR map";
        if (stage) {
            kprintf(KLOG_ATTR, "[usb] %u:%u.%u failed: %s\n", dev.bus, dev.dev, dev.fn, stage);
            continue;
        }
        if (!usb_parts_hc_start(hc)) active++;
        /* Keep failed HC storage too: quarantine or failed detach can retain it. */
        used++;
    }
    if (!active) return;
#ifdef USB_STAT_DIAG
    stat_hosts = usb_hcd.hc;
    stat_count = used;
#endif
    if (usb_resident_tick_set(usb_core.service))
        kprintf(KLOG_ATTR, "[usb] tick register failed\n");
    run_service(usb_core.service);
}

int usbp_dma_alloc(u32 size, u32 align, struct usb_dma *out)
{
    struct dma_buf buf;
    int rc = dma_alloc(size, align, DMA_PHYS_LIMIT, &buf);
    if (rc) return rc;
    *out = (struct usb_dma){.bus = buf.pa, .va = buf.va, .size = buf.size};
    return 0;
}

int usbp_dma_free(struct usb_dma *d)
{
    struct dma_buf buf = {.pa = d->bus, .va = d->va, .size = d->size};
    return dma_free(&buf);
}

int usbp_dma_quarantine(struct usb_dma *d)
{
    struct dma_buf buf = {.pa = d->bus, .va = d->va, .size = d->size};
    return dma_mark_leaked(&buf);
}

void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir)
{
    (void)d; (void)off; (void)len; (void)dir;
    __asm__ volatile("" ::: "memory"); /* PC-98 PCI snoops main memory. */
}

void *usbp_mem_alloc(u32 bytes) { return kmalloc(bytes); }
void usbp_mem_free(void *p) { kfree(p); }
u32 usbp_irq_save(void) { return irq_save(); }
void usbp_irq_restore(u32 flags) { irq_restore(flags); }
u32 usbp_ms(void) { return in2_time_ms(); }

void usbp_log(const char *fmt, ...)
{
    /* i386 cdecl passes arguments as contiguous 32-bit stack slots,
     * matching the resident kvprintf interface. */
    va_list args;
    va_start(args, fmt);
    if (in_service) {
        pc98_usb_service_log(fmt, (const u32 *)args);
    } else {
        kvprintf(KLOG_ATTR, fmt, (const u32 *)args);
        kprintf(KLOG_ATTR, "\n");
    }
    va_end(args);
}
