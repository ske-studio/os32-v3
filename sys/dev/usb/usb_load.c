#include "sys/hal/time/cpu_calibrate.h"
#include "usb_platform.h"
#include "usb_parts.h"
#include "usb_imports.h"
#include "ohci_imports.h"
#include "ehci_imports.h"
#include "xgip_imports.h"
#include "usbkbd_imports.h"
#include "usbstor_imports.h"
#include "usbmouse_imports.h"
#include "hidpad_imports.h"

#include "sys/kern/irq/irq.h"
#include "sys/kern/mm/dma_pool.h"

#include "sys/kern/mm/pgalloc.h"
#include "redir_access.h"

int usbp_dma_pages(const void *va, u32 len, int to_mem, u32 *pages)
{
    struct caller_access caller;
    u32 addr = (uptr)va;
    u32 page = addr & ~(PAGE_SIZE - 1);
    u32 flags = usbp_irq_save();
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
    usbp_irq_restore(flags);
    return rc;
}

void *usbp_win_alloc(u32 bytes)
{
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, bytes / PAGE_SIZE,
                               MEM_PHYS_EXEC_FLOOR / PAGE_SIZE, pgalloc_limit_pfn(),
                               LEDGER_TOP_DOWN, &pfn)) return 0;
    return P2V(pfn * PAGE_SIZE);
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

void usb_load_ehci(void)
{
    usb_parts_load_hcd(&ehci_request, &usb_ehcd);
}

int usb_load(void)
{
    const struct module_request requests[] = {
        usb_request, ohci_request, xgip_request, usbkbd_request,
        usbstor_request, usbmouse_request, hidpad_request
    };
    return usb_parts_load(requests, sizeof(requests) / sizeof(requests[0]));
}

static struct usb_irq_slot {
    const struct usb_pci_fn *pci;
    int (*isr)(void *);
    void *arg;
} slots[USB_HC_SLOTS];

static int dispatch(unsigned irq, void *arg)
{
    struct usb_irq_slot *s = arg;
    (void)irq;
    return s->isr(s->arg) == USBP_IRQ_HANDLED ? IRQ_HANDLED : IRQ_NONE;
}

int usbp_irq_attach(const struct usb_pci_fn *f, int (*isr)(void *), void *arg)
{
    struct usb_irq_slot *slot = NULL;
    for (unsigned i = 0; i < USB_HC_SLOTS; i++) {
        if (slots[i].isr && slots[i].pci == f) return -1;
        if (!slots[i].isr) slot = &slots[i];
    }
    if (!slot || !isr || usbp_irq_line(f)) return -1;
    *slot = (struct usb_irq_slot){f, isr, arg};
    if (!irq_register(f->irq, dispatch, slot, IRQ_F_SHARED)) return 0;
    slot->isr = NULL;
    return -1;
}

void usbp_irq_detach(const struct usb_pci_fn *f)
{
    for (unsigned i = 0; i < USB_HC_SLOTS; i++) {
        struct usb_irq_slot *s = &slots[i];
        if (!s->isr || s->pci != f) continue;
        if (!irq_unregister(f->irq, dispatch, s)) s->isr = NULL;
        return;
    }
}

void usbp_udelay(u32 us) { cpu_delay_us(us); }
