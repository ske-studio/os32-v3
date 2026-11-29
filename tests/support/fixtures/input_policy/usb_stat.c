#include "os32_kapi_shared.h"
#include "sys/dev/usb/usb_internal.h"
#include "sys/dev/usb/usb_stat.h"

/* The fixture submits no DMA buffers. */
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir) {}

int probe(void)
{
    static struct usb_hc hc[2];
    static struct usb_dev d, gone;
    struct usb_stat s;
    struct usb_stat_view v = {.out = &s};
    if (usb_stat_read(&v, sizeof(v)) || s.hosts || s.hid) return 1;
    hc[0].state = HC_RUNNING;
    hc[0].nports = 3;
    hc[0].root_child[0] = hc[0].devices[1] = &d;
    hc[0].root_child[2] = hc[0].devices[USB_DEV_MAX] = &gone;
    gone.state = DEV_DETACHED;
    d.state = DEV_CONFIGURED;
    d.ifs[0] = (struct usb_iface){.class_code = USB_CLASS_HID, .attached = 1};
    d.ifs[1].class_code = USB_CLASS_HID;
    hc[1].state = HC_DEAD;
    hc[1].nports = 5;
    hc[1].failed_transfers = 7;
    const int results[] = {USB_X_OK, USB_X_SHORT, USB_X_CANCELLED, USB_X_TIMEOUT, USB_X_SHORT_NG};
    for (unsigned i = 0; i < sizeof(results) / sizeof(results[0]); i++) {
        struct usb_xfer x = {.state = XS_CB_PENDING, .error = results[i]};
        hc[0].active = &x;
        usb_xfer_callbacks(&hc[0]);
    }
    v.hosts = hc;
    v.count = 2;
    if (usb_stat_read(&v, sizeof(v))) return 2;
    return s.hosts != 1 || s.ports != 3 || s.connected != 1 ||
           s.devices != 1 || s.hid != 1 || s.failed != 9;
}
