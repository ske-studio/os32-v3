#include "usb_driver_contract.h"
#include "sys/dev/usb/usb_core.h"

int usbstor_module_init(const struct usb_class **out)
{
    *out = &usb_stor_class;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(const struct usb_class **);
} usbstor_module_ops = {1, usbstor_module_init};
