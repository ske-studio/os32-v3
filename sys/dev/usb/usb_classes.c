#include "sys/dev/usb/usb_internal.h"
#ifdef USB_XGIP_PAD
extern const struct usb_class xgip_pad_class;
#endif
const struct usb_class *const usb_classes[] = {
#ifdef USB_XGIP_PAD
    &xgip_pad_class,
#endif
    &hid_kbd_class, &hid_mouse_class, &usb_hub_class, 0
};
