#ifndef USB_STAT_H
#define USB_STAT_H
#include "usb_core.h"
#include "platform_usb_stat.h"

/* Executed in the paired kdebug module during one foreground request. */
static int usb_stat_read(void *buf, unsigned size)
{
    struct usb_stat_view *view = buf;
    if (!view || size != sizeof(*view)) return OS32_ERR_INVAL;
    struct usb_stat s = {0};
    for (unsigned i = 0; i < view->count; ++i) {
        const struct usb_hc *hc = &view->hosts[i];
        s.failed += hc->failed_transfers;
        if (hc->state != HC_RUNNING) continue;
        ++s.hosts;
        s.ports += hc->nports;
        for (unsigned p = 0; p < hc->nports; ++p)
            if (hc->root_child[p] && hc->root_child[p]->state != DEV_DETACHED)
                ++s.connected;
        for (unsigned a = 1; a <= USB_DEV_MAX; ++a) {
            const struct usb_dev *d = hc->devices[a];
            if (!d || d->state != DEV_CONFIGURED) continue;
            ++s.devices;
            for (unsigned f = 0; f < USB_DEV_IFACE_MAX; ++f)
                if (d->ifs[f].attached && d->ifs[f].class_code == USB_CLASS_HID)
                    ++s.hid;
        }
    }
    *view->out = s;
    return 0;
}
#endif
