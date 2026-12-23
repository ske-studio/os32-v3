#include "sys/dev/usb/usb_internal.h"

const struct usb_class *usb_class_table[USB_CLASS_MAX] = { &usb_hub_class };

void usb_class_register(const struct usb_class *cls)
{
    for (u32 i = 0; i < USB_CLASS_MAX; ++i) {
        if (!usb_class_table[i]) {
            usb_class_table[i] = cls;
            return;
        }
    }
}
