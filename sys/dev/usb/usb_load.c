#include "sys/hal/time/cpu_calibrate.h"
#include "usb_platform.h"
#include "usb_parts.h"
#include "usb_imports.h"
#include "ohci_imports.h"
#include "xgip_imports.h"
#include "usbkbd_imports.h"
#include "usbstor_imports.h"
#include "usbmouse_imports.h"
#include "hidpad_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "os32_kapi_shared.h"

#include "usb_platform.h"
#include "sys/kern/irq/irq.h"
#include "sys/kern/mm/dma_pool.h"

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

extern const u32 usb_kexports[];
extern const struct module_symbol_contract usb_import_contracts[], usb_export_contracts[];

extern const u32 ohci_kexports[];
extern const struct module_symbol_contract ohci_import_contracts[], ohci_export_contracts[];

extern const u32 xgip_kexports[];
extern const struct module_symbol_contract xgip_import_contracts[], xgip_export_contracts[];

extern const u32 usbkbd_kexports[];
extern const u32 usbstor_kexports[];
extern const struct module_symbol_contract usbkbd_import_contracts[], usbkbd_export_contracts[];
extern const struct module_symbol_contract usbstor_import_contracts[], usbstor_export_contracts[];

extern const u32 usbmouse_kexports[];
extern const struct module_symbol_contract usbmouse_import_contracts[], usbmouse_export_contracts[];

extern const u32 hidpad_kexports[];
extern const struct module_symbol_contract hidpad_import_contracts[], hidpad_export_contracts[];

int usb_load(void)
{
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request requests[] = {
        {
            .path = SYS_USB_MOD, .name = "usb",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USB_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USB_IMPORT_COUNT, usb_import_contracts,
                       usb_export_contracts, MODULE_ID_USB},
            .imports = usb_kexports
        }, {
            .path = SYS_OHCI_MOD, .name = "ohci",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, OHCI_MODULE_ABI_GEN,
                       pair, 1, pair_valid, OHCI_IMPORT_COUNT, ohci_import_contracts,
                       ohci_export_contracts, MODULE_ID_OHCI},
            .imports = ohci_kexports
        }, {
            .path = SYS_XGIP_MOD, .name = "xgip",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, XGIP_MODULE_ABI_GEN,
                       pair, 1, pair_valid, XGIP_IMPORT_COUNT, xgip_import_contracts,
                       xgip_export_contracts, MODULE_ID_XGIP},
            .imports = xgip_kexports
        }, {
            .path = SYS_USBKBD_MOD, .name = "usbkbd",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USBKBD_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USBKBD_IMPORT_COUNT, usbkbd_import_contracts,
                       usbkbd_export_contracts, MODULE_ID_USBKBD},
            .imports = usbkbd_kexports
        }, {
            .path = SYS_USBSTOR_MOD, .name = "usbstor",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USBSTOR_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USBSTOR_IMPORT_COUNT, usbstor_import_contracts,
                       usbstor_export_contracts, MODULE_ID_USBSTOR},
            .imports = usbstor_kexports
        }, {
            .path = SYS_USBMOUSE_MOD, .name = "usbmouse",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, USBMOUSE_MODULE_ABI_GEN,
                       pair, 1, pair_valid, USBMOUSE_IMPORT_COUNT, usbmouse_import_contracts,
                       usbmouse_export_contracts, MODULE_ID_USBMOUSE},
            .imports = usbmouse_kexports
        }, {
            .path = SYS_HIDPAD_MOD, .name = "hidpad",
            .policy = {KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, HIDPAD_MODULE_ABI_GEN,
                       pair, 1, pair_valid, HIDPAD_IMPORT_COUNT, hidpad_import_contracts,
                       hidpad_export_contracts, MODULE_ID_HIDPAD},
            .imports = hidpad_kexports
        }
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
