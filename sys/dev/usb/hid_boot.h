#ifndef USB_HID_BOOT_H
#define USB_HID_BOOT_H
#include "sys/dev/usb/hid_iface.h"
#include "sys/dev/usb/hid_report.h"
/* HID 1.11 Appendix B.1, input only. FreeBSD ukbd_attach, ums_attach,
 * ukbd_intr_callback and usb_do_clear_stall_callback. */
static const u8 hid_kbd_boot_desc[] = {
    0x05,0x01, 0x09,0x06, 0xa1,0x01, 0x05,0x07, 0x19,0xe0, 0x29,0xe7,
    0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
    0x75,0x08, 0x95,0x01, 0x81,0x01, 0x95,0x06,
    0x26,0xff,0x00, 0x19,0x00, 0x2a,0xff,0x00, 0x81,0x00, 0xc0 };
struct hid_boot {
    struct usb_xfer x;
    struct hid_report report;
    struct usb_dma desc;
    const u8 *ep;
    u16 length;
    struct usb_dev *dev;
    struct usb_iface *iface;
    u8 stage, stopped, app;
};
/* Generated metadata: norepeat returns 0/1 (1 suppresses repeat).
 * order returns the group number: 0 = modifiers 0xE0..0xE7,
 * 1 = lock (including 0x90/0x91), 2 = remaining usages.
 * Emit groups in that order, with usages ascending within each group. */
int hid_kbd_repeatable(u8 usage);
u8 hid_kbd_order(u8 usage);
static void hid_input_release(struct hid_boot *b);
static void hid_gone(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_boot *b = f->sc;
    (void)d;
    if (b && !b->stopped) {
        b->stopped = 1;
        hid_input_release(b);
    }
}
static void hid_stop(struct hid_boot *b)
{
    if (!b) return;
    hid_gone(b->dev, b->iface);
    usb_ctrl_cancel_owner(b->dev, b->iface);
    if (b->x.open) usb_xfer_unsetup_begin(&b->x);
}

static void hid_halt_done(struct usb_ctrl_req *r);
static void hid_in_recover(struct hid_boot *b)
{
    if (usb_clear_halt(&b->x, hid_halt_done, b) < 0)
        (void)usb_xfer_start(&b->x);
}
static void hid_halt_done(struct usb_ctrl_req *r)
{
    struct hid_boot *b = r->ctx;
    if (b->stopped || r->error == USB_X_CANCELLED) return;
    if (!r->error || r->error == USB_X_STALL) (void)usb_xfer_start(&b->x);
    else hid_in_recover(b);
}

static int hid_in_ok(struct hid_boot *b, struct usb_xfer *x)
{
    if (b->stopped || x->error == USB_X_CANCELLED) return 0;
    if (x->error == USB_X_OK || x->error == USB_X_SHORT) return 1;
    hid_in_recover(b);
    return 0;
}

enum { GET_REPORT_DESC, SET_PROTOCOL, SET_BOOT, SET_IDLE, OPEN_IN, WAIT_CONTROL, FAILED };
static void hid_control_done(struct usb_ctrl_req *r)
{
    struct hid_boot *b = r->ctx;
    if (b->stopped) return;
    int failed = 0;
    if (r->setup.request == USB_REQ_GET_DESCRIPTOR) {
        int ok = !r->error && r->actual == b->length &&
            hid_parse(&b->report, b->desc.va, b->length,
                      0x10000u | b->app);
        usb_dmamem_free(b->dev->hc, &b->desc);
        failed = !ok;
        if (!ok && b->app == 6 && !b->iface->app) {
            (void)hid_parse(&b->report, hid_kbd_boot_desc, sizeof(hid_kbd_boot_desc), HID_KEYBOARD);
            b->stage = SET_BOOT;
        } else b->stage = !ok ? FAILED : !b->iface->app ? SET_PROTOCOL :
                          b->app == 6 ? SET_IDLE : OPEN_IN;
    } else if (r->setup.request == USB_HID_SET_PROTOCOL) {
        failed = r->error;
        b->stage = b->app == 6 ? SET_IDLE : OPEN_IN;
    } else b->stage = OPEN_IN; /* SET_IDLE refusal is harmless. */
    if (failed)
        usbp_log("[usb] HID fail addr=%u iface=%u req=%02x err=%u len=%u/%u",
                 b->dev->addr, b->iface->num, r->setup.request, r->error,
                 r->actual, le16_rd(r->setup.length));
}

static int hid_progress(struct hid_boot *b, u8 proto, void (*done)(struct usb_xfer *))
{
    struct usb_setup s = { .type = USB_REQ_CLASS | USB_RECIP_INTERFACE };
    struct usb_dma *buf = 0;
    int rc = -USB_E_INVAL;
    if (b->stopped || b->stage == FAILED) goto fail;
    if (b->stage == WAIT_CONTROL) return -USB_E_BUSY;
    if (b->stage == OPEN_IN) {
        rc = usb_xfer_setup(b->dev, b->iface, b->ep, b->report.length, &b->x);
        if (rc < 0) goto fail;
        b->x.done = done;
        b->x.ctx = b;
        b->x.len = b->report.length;
        b->x.short_ok = 1;
        rc = usb_xfer_start(&b->x);
        if (rc < 0) goto fail;
        return 0;
    }
    if (b->stage == GET_REPORT_DESC) {
        b->ep = hid_endpoint(b->dev, b->iface, b->iface->app ? 0 : proto, &b->length);
        if (!b->ep || !b->length || b->length > USB_CFG_MAX) goto fail;
        buf = &b->desc;
        rc = usb_dmamem_alloc(b->dev->hc, USB_CFG_MAX, USB_CFG_MAX, buf);
        if (rc < 0) goto fail;
        s.type = USB_DIR_IN | USB_RECIP_INTERFACE;
        s.request = USB_REQ_GET_DESCRIPTOR;
        le16_wr(s.value, 0x2200);
        le16_wr(s.length, b->length);
    } else if (b->stage == SET_PROTOCOL || b->stage == SET_BOOT) {
        s.request = USB_HID_SET_PROTOCOL;
        le16_wr(s.value, 1);
        if (b->stage == SET_BOOT) s.value[0] = 0;
    } else s.request = USB_HID_SET_IDLE;
    le16_wr(s.index, b->iface->num);
    b->stage = WAIT_CONTROL;
    rc = usb_ctrl_async(b->dev, b->iface, &s, buf, 0, hid_control_done, b);
    if (rc >= 0) return -USB_E_BUSY;
fail:
    hid_stop(b);
    return rc == -USB_E_BUSY ? -USB_E_INVAL : rc;
}
static void hid_detach(struct usb_dev *d, struct usb_iface *f)
{
    (void)d;
    hid_stop(f->sc);
}
static void hid_release(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_boot *b = f->sc;
    if (!b) return;
    if (b->desc.va) usb_dmamem_free(d->hc, &b->desc);
    usbp_mem_free(b);
    f->sc = 0;
}
#endif
