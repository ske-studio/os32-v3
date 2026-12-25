#include "hid_report.h"
#include "usb_parts.h"
#include "kprintf.h"

struct usb_core_api usb_core;
struct usb_hcd usb_hcd;
static void *part_out;

static int part_start(struct module_record *record, u32 entry, u32 *exports)
{
    (void)record;
    (void)exports;
    int rc;
    if (part_out == &usb_core)
        rc = ((int (*)(struct usb_core_api *))(uptr)entry)(&usb_core);
    else if (part_out == &usb_hcd)
        rc = ((int (*)(struct usb_hcd *))(uptr)entry)(&usb_hcd);
    else
        rc = ((int (*)(const struct usb_class **))(uptr)entry)(part_out);
    return rc ? MODULE_INIT_FAILED : 0;
}

static int part_load(struct module_request q, void *out, struct module_handle *h)
{
    q.lifecycle.start = part_start;
    part_out = out;
    int rc = module_load(&q, h);
    if (!rc) rc = module_start(*h);
    kprintf(KLOG_ATTR, "[usb] %s rc=%d pair=%08x\n", q.name, rc, q.policy.pair_image_crc);
    return rc;
}

int usb_parts_load(const struct module_request *q, u32 n)
{
    struct module_handle owner, h;
    if (n < 2) return -USB_E_INVAL;
    int rc = part_load(q[0], &usb_core, &owner);
    if (rc) return rc;
    struct module_request ohci = q[1];
    ohci.dependencies = &owner;
    ohci.dependency_count = 1;
    rc = part_load(ohci, &usb_hcd, &h);
    if (rc) {
        module_abort(owner);
        return rc;
    }
    for (u32 i = 2; i < n; ++i) {
        struct module_request qclass = q[i];
        const struct usb_class *cls;
        qclass.dependencies = &owner;
        qclass.dependency_count = 1;
        if (!part_load(qclass, &cls, &h)) usb_core.class_register(cls);
    }
    return 0;
}

void usb_hc_dead(struct usb_hc *hc, u32 why)
{
    usb_core.hc_dead(hc, why);
}

int usb_xfer_setup(struct usb_dev *d, struct usb_iface *f, const u8 *epd, u32 size, struct usb_xfer *x)
{
    return usb_core.xfer_setup(d, f, epd, size, x);
}

int usb_xfer_setup_ext(struct usb_dev *d, struct usb_iface *f, const u8 *epd,
                       u32 max_len, struct usb_xfer *x)
{
    return usb_core.xfer_setup_ext(d, f, epd, max_len, x);
}

void usb_wait(int (*done)(void *), void *ctx)
{
    while (!done(ctx)) usbp_service_now();
}

int usb_xfer_start(struct usb_xfer *x)
{
    return usb_core.xfer_start(x);
}

void usb_xfer_unsetup_begin(struct usb_xfer *x)
{
    usb_core.xfer_unsetup_begin(x);
}

int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    return usb_core.ctrl_async(d, f, s, b, off, done, ctx);
}

void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f)
{
    usb_core.ctrl_cancel_owner(d, f);
}

int hid_parse(struct hid_report *r, const u8 *data, u32 len, u32 app)
{
    return usb_core.hid_parse(r, data, len, app);
}

int hid_read(const struct hid_report *r, const u8 *data, u32 len,
             int (*emit)(void *, u32, long long, u32), void *ctx)
{
    return usb_core.hid_read(r, data, len, emit, ctx);
}

int usb_parts_hc_start(struct usb_hc *hc)
{
    const struct usb_pci_fn *f = &hc->pci;
    hc->ops = usb_hcd.ops;
    hc->has_irq = !usbp_irq_attach(f, usb_hcd.isr, hc);
    if (!hc->has_irq)
        usbp_log("[usb] %u:%u.%u IRQ unavailable, polling", f->bus, f->dev, f->fn);
    if (!hc->ops->start(hc)) {
        if (!usb_core.hc_register(hc)) return 0;
        usbp_log("[usb] %u:%u.%u HC register failed", f->bus, f->dev, f->fn);
        usb_hc_dead(hc, USB_WHY_START);
    }
    if (hc->has_irq) usbp_irq_detach(f);
    return -1;
}
