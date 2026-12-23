/* Takeover: FreeBSD (BSD-2) controller/ohci.c:183-214, ohci_pci.c.
 * PCI resources: Open Firmware PCI Binding 2.1. No BAR sizing writes.
 * IRQ-less OHCI: MIE stays clear; the 100Hz resident slot runs usb_service. */
#ifdef INPUT_MEASURE_DIAG
#include "sys/kern/kdebug/input_measure_clock.h"
#endif
#include "usb_boot.h"
#include "platform_usb_stat.h"
#include "sys/dev/usb/usb_core.h"
#include "sys/dev/usb/ohci_priv.h"
#include "endian_dma.h"
#include "sys/kern/mm/kmalloc.h"
#include "sys/kern/mm/paging.h"
#include "kstring.h"
extern const struct usb_hc_ops ohci_ops;
static struct usb_hc controllers[PM_USB_CONTROLLERS];
static u8 observed[PM_USB_CONTROLLERS][USB_DEV_MAX + 1];
static u32 count, active, last_service_ms;
#ifdef USB_STAT_DIAG
void platform_usb_stat_view(struct usb_stat_view *view)
{
    view->hosts = controllers;
    view->count = count;
}
#endif

static void service(void)
{
    last_service_ms = usbp_ms();
#ifdef INPUT_MEASURE_DIAG
    struct input_measure_stamp stamp = input_measure_start();
#endif
    usb_service();
#ifdef INPUT_MEASURE_DIAG
    input_measure_finish(stamp, INPUT_MEASURE_USB);
#endif
    for (u32 i = 0; i < count; i++) {
        struct usb_hc *hc = &controllers[i];
        for (u32 a = 1; a <= USB_DEV_MAX; a++) {
            struct usb_dev *d = hc->devices[a];
            int present = d && d->state == DEV_CONFIGURED;
            if (present && !observed[i][a]) {
                u32 cls = d->ddesc[4], sub = d->ddesc[5], proto = d->ddesc[6];
                if (!cls && d->cfg) {
                    for (u32 off = 0; off + 9 <= d->cfg_len && d->cfg[off] >= 2;
                         off += d->cfg[off]) {
                        if (d->cfg[off + 1] == 4) {
                            cls = d->cfg[off + 5]; sub = d->cfg[off + 6]; proto = d->cfg[off + 7]; break;
                        }
                    }
                }
                usbp_log("USB DEV addr=%u vid:pid=%04x:%04x class=%02x subclass=%02x protocol=%02x",
                         a, d->ddesc[8] | ((u32)d->ddesc[9] << 8),
                         d->ddesc[10] | ((u32)d->ddesc[11] << 8), cls, sub, proto);
            } else if (!present && observed[i][a]) usbp_log("USB DETACH addr=%u", a);
            observed[i][a] = present;
        }
    }
}
static int takeover(struct usb_hc *hc)
{
    volatile u8 *r = hc->regs;
    u32 ctl = mmio_rd32_le(r + OHCI_CONTROL);
    hc->firmware = ohci_firmware_read(r, ctl);
    if (ctl & OHCI_CTL_IR) {
        mmio_wr32_le(r + OHCI_COMMAND_STATUS, OHCI_CMD_OCR);
        for (u32 i = 0; i < 100; i++) {
            usbp_udelay(1000);
            if (!(mmio_rd32_le(r + OHCI_CONTROL) & OHCI_CTL_IR)) break;
        }
        /* FreeBSD controller/ohci.c:ohci_controller_init */
        if (mmio_rd32_le(r + OHCI_CONTROL) & OHCI_CTL_IR)
            usbp_log("[usb] %u:%u.%u warning: IR remains after OCR, forcing reset",
                     hc->pci.bus, hc->pci.dev, hc->pci.fn);
    }
    mmio_wr32_le(r + OHCI_INTERRUPT_DISABLE, OHCI_INTR_ALL);
    /* NetBSD dev/usb/ohci.c:ohci_init preserves firmware RWC. */
    mmio_wr32_le(r + OHCI_CONTROL, (ctl & OHCI_CTL_RWC) | OHCI_CTL_RESET);
    usbp_udelay(100000);
    if (usbp_cfg_cmd(&hc->pci, 2, 4)) return -1;
    usbp_log("USB TAKEOVER quiet");
    return 0;
}
/* Enumeration allocates; never enter the heap the foreground is editing. */
static void service_tick(void)
{
    if (!kmalloc_busy) service();
}
void pm_usb_scan(void)
{
    for (u32 root = 0; root < pm_usb_root_count && count < PM_USB_CONTROLLERS; root++) {
        struct pm_usb_root *pm_usb_root = &pm_usb_roots[root];
        pm_usb_root->pci = (struct pm_pci){pm_usb_root->first, pm_usb_root->last, 0,
                                          pm_bridge_lookup(pm_usb_root->host_id)};
        if (!pm_usb_root->pci.bridge) continue;
        for (u32 bus = pm_usb_root->first; bus <= pm_usb_root->last; bus++)
            for (u32 dev = bus == pm_usb_root->first ? 11 : 0; dev < 32; dev++)
                for (u32 fn = 0; fn < 8 && count < PM_USB_CONTROLLERS; fn++) {
                    struct usb_hc *hc = &controllers[count];
                    hc->pci = (struct usb_pci_fn){.root = pm_usb_root, .bus = bus, .dev = dev, .fn = fn};
                    struct usb_pci_fn first = {.root = pm_usb_root, .bus = bus, .dev = dev, .fn = 0};
                    if (fn && !(usbp_cfg_read32(&first, 0x0c) & 0x00800000u)) break;
                    u32 id = usbp_cfg_read32(&hc->pci, 0);
                    if ((id & 0xffff) == 0xffff) { if (!fn) break; continue; }
                    if ((usbp_cfg_read32(&hc->pci, 8) >> 8) != 0x0c0310) continue;
                    hc->pci.vendor = id; hc->pci.device = id >> 16;
                    u32 bar = usbp_cfg_read32(&hc->pci, 0x10);
                    if ((bar & 15) || !(bar & ~15u)) continue;
                    hc->pci.bar_base[0] = bar; hc->pci.bar_size[0] = PM_USB_PAGE;
                    if (usbp_mmio_map(&hc->pci, 0, &hc->regs)) continue;
                    if (usbp_cfg_cmd(&hc->pci, 2, 0) || takeover(hc)) {
                        usbp_mmio_unmap(&hc->pci, 0);
                        continue;
                    }
                    hc->ops = &ohci_ops;
                    if (hc->ops->start(hc)) {
                        /* A dead HC owns quarantined DMA until reboot. */
                        if (hc->state == HC_DEAD) count++;
                        usbp_log("USB START error"); continue;
                    }
                    count++;
                    if (usb_hc_register(hc)) {
                        usb_hc_dead(hc, USB_WHY_START);
                        usbp_log("USB REGISTER error"); continue;
                    }
                    active++;
                    usbp_log("USB HC bdf=%02x:%02x.%u ports=%u", bus, dev, fn, hc->nports);
                }
    }
    last_service_ms = usbp_ms();
    if (active && usbp_tick_attach(service_tick)) usbp_log("USB TICK error");
}

/* AC-CTX-1: USER syscalls dispatch in FG1 with EE=1.
 * Poll only USB at real 10ms intervals under the saved IRQ state;
 * DEC alone owns tick_count and its catch-up dispatch. */
void pm_usb_poll(void)
{
    u32 flags = usbp_irq_save();
    if (active && (u32)(usbp_ms() - last_service_ms) >= 10) service();
    usbp_irq_restore(flags);
}
