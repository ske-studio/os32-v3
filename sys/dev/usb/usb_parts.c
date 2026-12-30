#include "hid_report.h"
#include "usb_parts.h"

struct usb_core_api usb_core;
struct usb_hcd usb_hcd;
struct usb_hcd usb_ehcd;
static struct module_handle owner;
static void *part_out;
static enum part_kind { PART_CORE, PART_HCD, PART_CLASS } part_kind;

static int part_start(struct module_record *record, u32 entry, u32 *exports)
{
    (void)record;
    (void)exports;
    int rc;
    if (part_kind == PART_CORE)
        rc = ((int (*)(struct usb_core_api *))(uptr)entry)(&usb_core);
    else if (part_kind == PART_HCD)
        rc = ((int (*)(struct usb_hcd *))(uptr)entry)(part_out);
    else
        rc = ((int (*)(const struct usb_class **))(uptr)entry)(part_out);
    return rc ? MODULE_INIT_FAILED : 0;
}

static int part_load(struct module_request q, enum part_kind kind, void *out,
                     struct module_handle *h)
{
    part_kind = kind;
    part_out = out;
    int rc = module_part_load(&q, &(struct module_lifecycle){.start = part_start}, 0, h);
    module_part_log(q.name, rc);
    return rc;
}

int usb_parts_load_hcd(const struct module_request *q, struct usb_hcd *out)
{
    struct module_handle h;
    struct module_request hcd = *q;
    hcd.dependencies = &owner;
    hcd.dependency_count = 1;
    int rc = part_load(hcd, PART_HCD, out, &h);
    if (rc) *out = (struct usb_hcd){0};
    return rc;
}

int usb_parts_load(const struct module_request *q, u32 n)
{
    struct module_handle h;
    if (n < 2) return -USB_E_INVAL;
    int rc = part_load(q[0], PART_CORE, &usb_core, &owner);
    if (rc) return rc;
    rc = usb_parts_load_hcd(&q[1], &usb_hcd);
    if (rc) {
        module_abort(owner);
        return rc;
    }
    for (u32 i = 2; i < n; ++i) {
        struct module_request qclass = q[i];
        const struct usb_class *cls;
        qclass.dependencies = &owner;
        qclass.dependency_count = 1;
        if (!part_load(qclass, PART_CLASS, &cls, &h)) usb_core.class_register(cls);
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

int usb_parts_hc_start(const struct usb_hcd *hcd, struct usb_hc *hc)
{
    const struct usb_pci_fn *f = &hc->pci;
    hc->ops = hcd->ops;
    hc->has_irq = hcd->isr && !usbp_irq_attach(f, hcd->isr, hc);
    if (hcd->isr && !hc->has_irq)
        usbp_log("[usb] %u:%u.%u IRQ unavailable, polling", f->bus, f->dev, f->fn);
    if (!hc->ops->start(hc)) {
        if (!usb_core.hc_register(hc)) return 0;
        usbp_log("[usb] %u:%u.%u HC register failed", f->bus, f->dev, f->fn);
        usb_hc_dead(hc, USB_WHY_START);
    }
    if (hc->has_irq) usbp_irq_detach(f);
    return -1;
}
