/* uPD720101: Renesas S16265EJ5V0DS pp.1,3; FreeBSD ohci_pci_match.
 * Take BAR0 from the boot enumeration cache. Stage (c) owns firmware handoff. */
#include "usb_probe.h"
#include "sys/dev/usb/ohci_priv.h"
#include "sys/dev/usb/usb_shell.h"
#include "kprintf.h"
#include "sys/hal/input/in2_int.h"
#include "sys/hal/time/cpu_calibrate.h"
#include "sys/kern/irq/tick.h"
#include "tick_order.h"
#include "io.h"
#include "sys/dev/pci/pci.h"
#include "sys/dev/pci/pci_barsize.h"

static u16 blocked_slots[PCI_MAX_DEVS];
static unsigned blocked_count;

static int usb_resource(const struct pci_dev *dev, struct usb_pci_fn *out)
{
    struct pci_bar_resource bar;
    if (pci_bar_get(dev->bus, dev->dev, dev->fn, PCI_CFG_BAR0, &bar) ||
        bar.kind != PCI_BAR_MEM32 || bar.prefetch || bar.unassigned ||
        !bar.base || !bar.len)
        return -1;

    *out = (struct usb_pci_fn){
        .bus = dev->bus, .dev = dev->dev, .fn = dev->fn, .irq = dev->irq_line,
        .vendor = dev->vendor, .device = dev->device,
        .bar_base = {bar.base}, .bar_size = {bar.len},
    };
    return 0;
}

u32 usbp_cfg_read32(const struct usb_pci_fn *f, u32 reg)
{
    return pci_cfg_read32(f->bus, f->dev, f->fn, reg);
}

#define EHCI_BAR_BYTES 256u

static int quiesce_function(const struct pci_dev *dev, u32 *blocked)
{
    struct usb_hc hc = {.pci = {.bus=dev->bus, .dev=dev->dev, .fn=dev->fn,
                                .vendor=dev->vendor, .device=dev->device}};
    struct pci_bar_resource bar;
    *blocked = 1;
    if (pci_bar_get(dev->bus, dev->dev, dev->fn, PCI_CFG_BAR0, &bar) ||
        bar.kind != PCI_BAR_MEM32 || bar.prefetch || bar.len != EHCI_BAR_BYTES)
        goto disable;
    if (bar.unassigned || !bar.base) {
        int rc = usbp_cfg_cmd(&hc.pci, 0, PCI_CMD_BUS_MASTER | PCI_CMD_MEM_ENABLE);
        *blocked = rc != 0; /* Without a BAR, reset routing belongs to OHCI. */
        return rc;
    }
    hc.pci.bar_base[0] = bar.base;
    hc.pci.bar_size[0] = bar.len;
    if (usbp_mmio_map(&hc.pci, 0, &hc.regs)) goto disable;
    if (usbp_cfg_cmd(&hc.pci, PCI_CMD_MEM_ENABLE, 0)) {
        usbp_mmio_unmap(&hc.pci, 0);
        goto disable;
    }
    int rc = ehci_early_quiesce(&hc, blocked);
    usbp_mmio_unmap(&hc.pci, 0);
    return rc;
disable:
    usbp_cfg_cmd(&hc.pci, 0, PCI_CMD_BUS_MASTER | PCI_CMD_MEM_ENABLE);
    return -1;
}

static u8 ehci_quiet[PCI_MAX_DEVS];

int usbp_ehci_next(u32 *cur, struct usb_hc *hc)
{
    struct pci_dev dev;
    while (!pci_get(*cur, &dev)) {
        if (ehci_quiet[(*cur)++] && !usb_resource(&dev, &hc->pci)) return 0;
    }
    return -1;
}

static u8 ohci_quiet[PCI_MAX_DEVS];

static struct ohci_firmware firmware[PCI_MAX_DEVS];

int usbp_hc_next(u32 *cur, struct usb_hc *hc)
{
    struct pci_dev dev;
    while (!pci_get(*cur, &dev)) {
        u32 index = (*cur)++;
        if (!ohci_quiet[index]) continue;
        unsigned i = 0;
        while (i < blocked_count && blocked_slots[i] != ((dev.bus << 8) | dev.dev)) i++;
        *hc = (struct usb_hc){0};
        if (i == blocked_count && !usb_resource(&dev, &hc->pci)) {
            hc->firmware = firmware[index];
            return 0;
        }
        usbp_log("[usb] %u:%u.%u failed: PCI/BAR", dev.bus, dev.dev, dev.fn);
    }
    return -1;
}

void pc98_usb_early_quiesce(void)
{
    struct pci_dev dev;
    blocked_count = 0;
    for (u32 i = 0; pci_get(i, &dev) == 0; ++i) {
        ehci_quiet[i] = 0;
        if (dev.vendor != 0x1033 || dev.device != 0x00e0 ||
            dev.class != 12 || dev.subclass != 3 || dev.progif != 0x20) continue;
        u32 blocked;
        int rc = quiesce_function(&dev, &blocked);
        ehci_quiet[i] = !rc;
        if (blocked) blocked_slots[blocked_count++] = (dev.bus << 8) | dev.dev;
        kprintf(KLOG_ATTR, "[usb] %u:%u.%u EHCI %s, OHCI %s\n", dev.bus, dev.dev, dev.fn,
                rc ? "failed" : "quiet", blocked ? "blocked" : "ready");
    }
    /* Stop even companions whose EHCI routing prevents a later start. */
    for (u32 i = 0; pci_get(i, &dev) == 0; ++i) {
        ohci_quiet[i] = 0;
        if (!pc98_usb_is_ohci(&dev)) continue;
        struct usb_hc hc = {.pci = {.bus=dev.bus, .dev=dev.dev, .fn=dev.fn}};
        if (!usb_resource(&dev, &hc.pci) && !usbp_mmio_map(&hc.pci, 0, &hc.regs)) {
            ohci_quiet[i] = ohci_takeover(&hc) == 0;
            firmware[i] = hc.firmware;
            usbp_mmio_unmap(&hc.pci, 0);
        }
        if (!ohci_quiet[i]) {
            usbp_cfg_cmd(&hc.pci, 0, PCI_CMD_BUS_MASTER | PCI_CMD_MEM_ENABLE);
            kprintf(KLOG_ATTR, "[usb] %u:%u.%u OHCI quiesce failed\n", dev.bus, dev.dev, dev.fn);
        }
    }
}

/* The BIOS semaphore shares a dword with the OS byte. Select only its lane. */
int usbp_cfg_write8(const struct usb_pci_fn *f, u32 reg, u8 value)
{
    unsigned flags = irq_save();
    outpd(PCI_CFG_ADDR_PORT, pci_cfg_addr(f->bus, f->dev, f->fn, reg));
    outp(PCI_CFG_DATA_PORT + (reg & 3), value);
    irq_restore(flags);
    return 0;
}

int usbp_cfg_cmd(const struct usb_pci_fn *f, u16 set, u16 clear)
{
    u16 cmd = usbp_cfg_read32(f, PCI_CFG_COMMAND);
    return pci_cfg_write16(f->bus, f->dev, f->fn, PCI_CFG_COMMAND, (cmd | set) & ~clear);
}

int usbp_irq_line(const struct usb_pci_fn *f)
{
    (void)f;
    return 0;
}

void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir)
{
    (void)d; (void)off; (void)len; (void)dir;
    __asm__ volatile("" ::: "memory"); /* PC-98 PCI snoops main memory. */
}

u32 usbp_ms(void) { return in2_time_ms(); }

int usbp_tick_attach(void (*fn)(void))
{
    return tick_register(PC98_TICK_USB, fn);
}
