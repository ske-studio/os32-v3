#include "usb_driver_contract.h"
#include "sys/dev/usb/usb_core.h"

int usbmouse_module_init(const struct usb_class **out)
{
    *out = &hid_mouse_class;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(const struct usb_class **);
} usbmouse_module_ops = {1, usbmouse_module_init};
