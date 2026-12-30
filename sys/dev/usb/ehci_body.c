#include "usb_driver_contract.h"
#include "sys/dev/usb/ehci_priv.h"

int ehci_module_init(struct usb_hcd *out)
{
    static struct usb_hc host;
    *out = (struct usb_hcd){
        .ops = &ehci_ops,
        .hc = &host, .hc_max = 1
    };
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(struct usb_hcd *);
} ehci_module_ops = {1, ehci_module_init};
