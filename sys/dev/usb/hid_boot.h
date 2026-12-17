#ifndef USB_HID_BOOT_H
#define USB_HID_BOOT_H
#include "sys/dev/usb/usb_internal.h"
#include "sys/dev/usb/hid_report.h"
/* USB HID 1.11 §7.2, Appendix B; FreeBSD ukbd.c:1344-1360,
 * ums.c:592-603. Cooperative control completion replaces synchronous waits. */
struct hid_boot {
    struct usb_xfer x;
    struct hid_report report;
    struct usb_dma desc;
    const u8 *ep;
    u16 length;
    struct usb_dev *dev;
    struct usb_iface *iface;
    u8 stage, stopped, kind;
};
/* Generated metadata: norepeat returns 0/1 (1 suppresses repeat).
 * order returns the group number: 0 = modifiers 0xE0..0xE7,
 * 1 = lock (including 0x90/0x91), 2 = remaining usages.
 * Emit groups in that order, with usages ascending within each group. */
u8 hid_kbd_norepeat(u8 usage);
int hid_kbd_repeatable(u8 usage);
u8 hid_kbd_order(u8 usage);
static const u8 *hid_endpoint(struct usb_dev *d, struct usb_iface *f, u8 proto, u16 *length)
{
    u32 off = 0;
    int selected = 0;
    while (off + 2 <= d->cfg_len) {
        const u8 *p = d->cfg + off;
        if (p[0] < 2 || off + p[0] > d->cfg_len) return 0;
        if (p[1] == USB_DESC_INTERFACE) {
            selected = p[0] >= 9 && p[2] == f->num && p[3] == f->alt &&
                p[5] == USB_CLASS_HID && p[6] == USB_HID_SUBCLASS_BOOT && p[7] == proto;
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
static void hid_gone(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_boot *b = f->sc;
    (void)d;
    if (b && !b->stopped) {
        b->stopped = 1;
        usbp_input_release(b->kind, f->src);
    }
}
static void hid_stop(struct hid_boot *b)
{
    if (!b) return;
    hid_gone(b->dev, b->iface);
    usb_ctrl_cancel_owner(b->dev, b->iface);
    if (b->x.open) usb_xfer_unsetup_begin(&b->x);
}

enum { GET_REPORT_DESC, SET_PROTOCOL, SET_IDLE, OPEN_IN, WAIT_CONTROL, FAILED };
static void hid_control_done(struct usb_ctrl_req *r)
{
    struct hid_boot *b = r->ctx;
    if (b->stopped) return;
    if (r->setup.request == USB_REQ_GET_DESCRIPTOR) {
        int ok = !r->error && r->actual == b->length &&
            hid_parse(&b->report, b->desc.va, b->length,
                      b->kind == USBP_INPUT_KBD ? HID_KEYBOARD : HID_MOUSE);
        usb_dmamem_free(b->dev->hc, &b->desc);
        b->stage = ok ? SET_PROTOCOL : FAILED;
    } else if (r->setup.request == USB_HID_SET_PROTOCOL) {
        b->stage = r->error ? FAILED : b->kind == USBP_INPUT_KBD ? SET_IDLE : OPEN_IN;
    } else b->stage = OPEN_IN; /* SET_IDLE refusal is harmless. */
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
        b->ep = hid_endpoint(b->dev, b->iface, proto, &b->length);
        if (!b->ep || !b->length || b->length > USB_CFG_MAX) goto fail;
        buf = &b->desc;
        rc = usb_dmamem_alloc(b->dev->hc, USB_CFG_MAX, USB_CFG_MAX, buf);
        if (rc < 0) goto fail;
        s.type = USB_DIR_IN | USB_RECIP_INTERFACE;
        s.request = USB_REQ_GET_DESCRIPTOR;
        le16_wr(s.value, 0x2200);
        le16_wr(s.length, b->length);
    } else if (b->stage == SET_PROTOCOL) {
        s.request = USB_HID_SET_PROTOCOL;
        le16_wr(s.value, 1);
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
