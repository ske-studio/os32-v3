#include "usb_driver_contract.h"
#include "sys/dev/usb/usb_core.h"

int usbkbd_module_init(const struct usb_class **out)
{
    *out = &hid_kbd_class;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(const struct usb_class **);
} usbkbd_module_ops = {1, usbkbd_module_init};
