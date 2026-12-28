#include "usb_driver_contract.h"
#include "sys/dev/usb/ohci_priv.h"

static int ohci_isr(void *arg)
{
    struct usb_hc *hc = arg;
    u32 pending = hc->ops->intr_collect(hc);
    hc->isr_pending |= pending;
    return pending ? USBP_IRQ_HANDLED : USBP_IRQ_NONE;
}

int ohci_module_init(struct usb_hcd *out)
{
    static struct usb_hc hosts[USB_HC_SLOTS];
    *out = (struct usb_hcd){
        .ops = &ohci_ops, .isr = ohci_isr,
        .hc = hosts, .hc_max = sizeof(hosts) / sizeof(hosts[0])
    };
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(struct usb_hcd *);
} ohci_module_ops = {1, ohci_module_init};
