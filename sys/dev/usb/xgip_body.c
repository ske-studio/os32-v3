#include "usb_driver_contract.h"
#include "sys/dev/usb/usb_core.h"

int xgip_module_init(const struct usb_class **out)
{
    *out = &xgip_pad_class;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(const struct usb_class **);
} xgip_module_ops = {1, xgip_module_init};
