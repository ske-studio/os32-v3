#ifndef USB_HID_IFACE_H
#define USB_HID_IFACE_H
#include "sys/dev/usb/usb_internal.h"

#define HID_APP_NONE 0xffu

static inline int hid_is_boot(const struct usb_iface *f)
{
    return f->subclass == USB_HID_SUBCLASS_BOOT &&
        (f->protocol == USB_HID_PROTOCOL_KBD || f->protocol == USB_HID_PROTOCOL_MOUSE);
}

/* proto 0 accepts any HID subclass and protocol. */
static inline const u8 *hid_endpoint(struct usb_dev *d, struct usb_iface *f, u8 proto, u16 *length)
{
    u32 off = 0;
    int selected = 0;
    while (off + 2 <= d->cfg_len) {
        const u8 *p = d->cfg + off;
        if (p[0] < 2 || off + p[0] > d->cfg_len) return 0;
        if (p[1] == USB_DESC_INTERFACE) {
            selected = p[0] >= 9 && p[2] == f->num && p[3] == f->alt &&
                p[5] == USB_CLASS_HID && (!proto || (p[6] == USB_HID_SUBCLASS_BOOT && p[7] == proto));
        } else if (selected && length && p[1] == USB_DESC_HID) {
            if (p[0] < 6 || p[0] != 6 + 3 * p[5]) return 0;
            for (unsigned j = 6; j < p[0]; j += 3)
                if (p[j] == 0x22) *length = le16_rd(p + j + 1);
        } else if (selected && p[1] == USB_DESC_ENDPOINT && p[0] >= 7 &&
                   (p[2] & USB_DIR_IN) && (p[3] & 3) == USB_EP_INTERRUPT)
            return p;
        off += p[0];
    }
    return 0;
}

static inline int hid_match(struct usb_dev *d, struct usb_iface *f, u8 proto, u8 app)
{
    return (proto && hid_endpoint(d, f, proto, 0)) ||
        (f->app == app && hid_endpoint(d, f, 0, 0));
}
#endif
