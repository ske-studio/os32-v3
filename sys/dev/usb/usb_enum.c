/* FB usb_device.c:1906-2039; usb_request.c:1352-1390,2056-2250. */
#include "sys/dev/usb/usb_walk.h"
#include "sys/dev/usb/hid_iface.h"
#include "sys/dev/usb/hid_report.h"

static void request_done(struct usb_ctrl_req *r)
{
    struct usb_walk *w = r->ctx;
    w->pending = 0; w->complete = 1; w->error = r->error; w->actual = r->actual;
    w->hc->explore.req = 0;
}
int usb_walk_request(struct usb_walk *w, struct usb_dev *d, u8 type, u8 req,
                     u16 value, u16 index, u16 len, struct usb_dma *buf)
{
    struct usb_setup s;
    int rc;
    if (w->pending) return 0;
    if (w->complete) { w->complete = 0; w->resource_deadline = 0; return 1; }
    kmemset(&s, 0, sizeof(s)); s.type = type; s.request = req;
    le16_wr(s.value, value); le16_wr(s.index, index); le16_wr(s.length, len);
    w->pending = 1;
    rc = usb_ctrl_async(d, 0, &s, buf, 0, request_done, w);
    if (rc < 0) {
        w->pending = 0;
        if (rc == -USB_E_NOMEM) {
            if (!w->resource_deadline) w->resource_deadline = usbp_ms() + USB_REQUEST_TIMEOUT_MS;
            if (!usb_due(usbp_ms(), w->resource_deadline)) return 0;
        }
        w->resource_deadline = 0;
        w->error = USB_X_IO; w->actual = 0; return 1;
    }
    return 0;
}
void usb_enum_reset(struct usb_walk *w)
{
    w->phase = w->desc_phase = w->desc_retry = w->config_retry = 0;
    w->descriptor_logged = w->config_logged = 0;
    w->iface = w->attach_failed = w->error = 0;
}
static int valid_mps(struct usb_dev *d, u8 mps)
{
    if (d->speed == USB_SPEED_LOW) return mps == 8;
    if (d->speed == USB_SPEED_HIGH) return mps == 64;
    return mps == 8 || mps == 16 || mps == 32 || mps == 64;
}
/* Return 0 while waiting, 1 success, -1 failure. */
static int device_desc(struct usb_walk *w)
{
    struct usb_dev *d = w->hc->explore.child;
    u16 len = (d->speed == USB_SPEED_FULL && w->desc_phase == 0) ? 8 : 18;
    u8 *b = w->scratch.va;
    if (!usb_walk_request(w, d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR,
                          USB_DESC_DEVICE << 8, 0, len, &w->scratch)) return 0;
    if (!w->error && w->actual == len && b[1] == USB_DESC_DEVICE &&
        valid_mps(d, b[7]) && (len == 8 || b[0] >= 18)) {
        d->ep0_mps = b[7];
        if (len == 8) { w->desc_phase = 1; return 0; }
        kmemcpy(d->ddesc, b, 18); w->desc_phase = w->desc_retry = 0; return 1;
    }
    if (d->speed == USB_SPEED_FULL && w->desc_phase == 0) {
        w->desc_phase = 2; d->ep0_mps = 8; return 0;
    }
    if (d->speed == USB_SPEED_FULL && w->desc_phase >= 2 && w->desc_phase < 4) {
        w->desc_phase++; d->ep0_mps = (w->desc_phase == 3) ? 16 : 32; return 0;
    }
    if (d->speed != USB_SPEED_FULL && !w->desc_retry++) return 0;
    w->desc_phase = w->desc_retry = 0; return -1;
}
static void cfg_drop(struct usb_walk *w)
{
    struct usb_explore *e = &w->hc->explore;
    struct usb_dev *d = e->child;
    if (e->cfgbuf) { usb_dmamem_free(w->hc, e->cfgbuf); usbp_mem_free(e->cfgbuf); e->cfgbuf = 0; }
    if (d->cfg) { usbp_mem_free(d->cfg); d->cfg = 0; d->cfg_len = 0; }
    kmemset(d->ifs, 0, sizeof(d->ifs));
    for (u32 i = 0; i < USB_DEV_IFACE_MAX; i++) d->ifs[i].num = 255;
}
enum cfg_failure { CFG_BUFFER, CFG_DESCRIPTOR, CFG_SET };

static void cfg_log_failure(struct usb_walk *w, enum cfg_failure reason)
{
    static const char *const messages[] = {
        "[usb] %u:%u.%u addr=%u config buffer failed",
        "[usb] %u:%u.%u addr=%u config descriptor failed",
        "[usb] %u:%u.%u addr=%u set config failed"
    };
    if (!(w->config_logged & (1u << reason))) {
        w->config_logged |= 1u << reason;
        usbp_log(messages[reason], w->hc->pci.bus, w->hc->pci.dev,
                 w->hc->pci.fn, w->hc->explore.old_addr);
    }
}
static void cfg_failed(struct usb_walk *w, enum cfg_failure reason)
{
    struct usb_explore *e = &w->hc->explore;
    cfg_log_failure(w, reason);
    cfg_drop(w); w->phase = 0; w->resource_deadline = 0;
    if (!w->config_retry++) {
        e->ret_step = EX_A5; e->re_retry = 0; e->step = EX_RE1; w->reset_phase = 0;
    } else e->step = EX_A6;
}
/* Probe non-boot HID before class matching. Only a pending request waits. */
static int hid_app_probe(struct usb_walk *w, struct usb_dev *d, struct usb_iface *f)
{
    static const u8 order[] = { 6, 2, 5, 4 }; /* Keyboard, Mouse, Gamepad, Joystick */
    struct usb_explore *e = &w->hc->explore;
    u16 len = 0;
    if (f->class_code != USB_CLASS_HID || hid_is_boot(f) || f->app) return 1;
    if (!hid_endpoint(d, f, 0, &len) || !len || len > USB_CFG_MAX) {
        f->app = HID_APP_NONE;
        return 1;
    }
    if (!e->cfgbuf) {
        e->cfgbuf = usbp_mem_alloc(sizeof(*e->cfgbuf));
        if (e->cfgbuf && usb_dmamem_alloc(w->hc, USB_CFG_MAX, USB_CFG_MAX, e->cfgbuf) < 0) {
            usbp_mem_free(e->cfgbuf);
            e->cfgbuf = 0;
        }
        if (!e->cfgbuf) {
            f->app = HID_APP_NONE;
            return 1;
        }
    }
    if (!usb_walk_request(w, d, USB_DIR_IN | USB_RECIP_INTERFACE, USB_REQ_GET_DESCRIPTOR,
                          0x2200, f->num, len, e->cfgbuf)) return 0;
    f->app = HID_APP_NONE;
    struct hid_report *r = !w->error && w->actual == len ? usbp_mem_alloc(sizeof(*r)) : 0;
    for (u32 i = 0; r && i < sizeof(order); i++) {
        if (hid_parse(r, e->cfgbuf->va, len, 0x10000u | order[i])) {
            f->app = order[i];
            break;
        }
    }
    if (r) usbp_mem_free(r);
    usb_dmamem_free(w->hc, e->cfgbuf);
    usbp_mem_free(e->cfgbuf);
    e->cfgbuf = 0;
    return 1;
}

/* 機器が使えるようになった時に 1 回。種別が装置に無ければ、最初の口の物。 */
static void log_device(const struct usb_dev *d)
{
    const struct usb_iface *f = &d->ifs[0];
    int own = d->ddesc[4] != 0;
    usbp_log("USB DEV addr=%u vid:pid=%04x:%04x class=%02x subclass=%02x protocol=%02x",
             d->addr, le16_rd(d->ddesc + 8), le16_rd(d->ddesc + 10),
             own ? d->ddesc[4] : f->class_code, own ? d->ddesc[5] : f->subclass,
             own ? d->ddesc[6] : f->protocol);
}

/* Include alternate settings and interfaces outside the parsed table. */
static int has_non_bulk(const u8 *p, u32 len)
{
    while (len >= 2 && p[0] >= 2 && p[0] <= len) {
        if (p[1] == USB_DESC_ENDPOINT && p[0] >= USB_ENDPOINT_DESC_LEN &&
            (p[3] & USB_EP_TYPE_MASK) != USB_EP_BULK) return 1;
        len -= p[0];
        p += p[0];
    }
    return 0;
}

static void disown_port(struct usb_walk *w)
{
    struct usb_hc *hc = w->hc;
    usb_port_op(w, USB_RH_DISOWN);
    if (!w->error)
        usbp_log("[usb] %u:%u.%u port=%u: not bulk-only, moved to USB 1.1 (full speed)",
                 hc->pci.bus, hc->pci.dev, hc->pci.fn, hc->explore.port);
    hc->explore.step = EX_ERR;
}

int usb_enum_step(struct usb_walk *w)
{
    struct usb_hc *hc = w->hc;
    struct usb_explore *e = &hc->explore;
    struct usb_dev *d = e->child;
    int rc;
    switch (e->step) {
    case EX_A1:
    case EX_RE3:
        if (w->phase == 0) {
            if (!usb_walk_request(w, d, 0, USB_REQ_SET_ADDRESS, e->old_addr, 0, 0, 0)) return 0;
            /* FB ignores SET_ADDRESS failure, including lost STATUS. */
            d->addr = e->old_addr; e->deadline_ms = usbp_ms() + 10; w->phase = 1;
            return 0;
        }
        if (!usb_due(usbp_ms(), e->deadline_ms)) return 0;
        w->phase = 0; e->step = (e->step == EX_A1) ? EX_A2 : EX_RE4; return 0;
    case EX_A2:
    case EX_RE4:
        rc = device_desc(w);
        if (!rc) return 0;
        if (rc > 0) { e->step = EX_A4; w->phase = 0; return 0; }
        if (!w->descriptor_logged)
            usbp_log("[usb] %u:%u.%u addr=%u device descriptor failed", hc->pci.bus,
                     hc->pci.dev, hc->pci.fn, e->old_addr);
        w->descriptor_logged = 1;
        if (e->step == EX_A2) {
            e->ret_step = EX_A2; e->re_count = 1; e->re_retry = 0;
            e->step = EX_RE1; w->reset_phase = 0; /* A2 recovery */
        } else {
            if (!e->re_retry++) { e->deadline_ms = usbp_ms() + 500; e->step = EX_RE_WAIT; }
            else if (e->ret_step == EX_A2 && e->re_count++ < 2) {
                e->re_retry = 0; e->step = EX_RE1; w->reset_phase = 0;
            } else if (e->ret_step == EX_A5) { cfg_drop(w); e->step = EX_A6; }
            else e->step = EX_ERR;
        }
        return 0;
    case EX_A4:
        if (!w->phase) {
            if (d->cfg) { usbp_mem_free(d->cfg); d->cfg = 0; d->cfg_len = 0; }
            if (!e->cfgbuf) {
                e->cfgbuf = usbp_mem_alloc(sizeof(*e->cfgbuf));
                if (!e->cfgbuf) {
                    if (!w->resource_deadline) w->resource_deadline = usbp_ms() + USB_REQUEST_TIMEOUT_MS;
                    if (usb_due(usbp_ms(), w->resource_deadline)) cfg_failed(w, CFG_BUFFER);
                    return 0;
                }
                if (usb_dmamem_alloc(hc, USB_CFG_MAX, USB_CFG_MAX, e->cfgbuf) < 0) {
                    usbp_mem_free(e->cfgbuf); e->cfgbuf = 0;
                    if (!w->resource_deadline) w->resource_deadline = usbp_ms() + USB_REQUEST_TIMEOUT_MS;
                    if (usb_due(usbp_ms(), w->resource_deadline)) cfg_failed(w, CFG_BUFFER);
                    return 0;
                }
            }
            if (!usb_walk_request(w, d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR,
                                  USB_DESC_CONFIG << 8, 0, 9, e->cfgbuf)) return 0;
            if (w->error || w->actual != 9 || ((u8 *)e->cfgbuf->va)[1] != USB_DESC_CONFIG) { cfg_failed(w, CFG_DESCRIPTOR); return 0; }
            w->cfg_length = le16_rd((u8 *)e->cfgbuf->va + 2);
            if (w->cfg_length < 9) { cfg_failed(w, CFG_DESCRIPTOR); return 0; }
            if (w->cfg_length > USB_CFG_MAX) {
                if (!e->hub && d->speed == USB_SPEED_HIGH) { disown_port(w); return 0; }
                w->cfg_length = USB_CFG_MAX;
            }
            w->phase = 1; return 0;
        }
        if (!usb_walk_request(w, d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR,
                              USB_DESC_CONFIG << 8, 0, w->cfg_length, e->cfgbuf)) return 0;
        if (w->error || w->actual != w->cfg_length) { cfg_failed(w, CFG_DESCRIPTOR); return 0; }
        if (!e->hub && d->speed == USB_SPEED_HIGH && has_non_bulk(e->cfgbuf->va, w->cfg_length)) {
            disown_port(w); return 0;
        }
        le16_wr((u8 *)e->cfgbuf->va + 2, w->cfg_length);
        d->cfg = usbp_mem_alloc(w->cfg_length);
        if (!d->cfg) { cfg_log_failure(w, CFG_BUFFER); cfg_drop(w); e->step = EX_ERR; return 0; }
        d->cfg_len = w->cfg_length; kmemcpy(d->cfg, e->cfgbuf->va, d->cfg_len);
        usb_dmamem_free(hc, e->cfgbuf); usbp_mem_free(e->cfgbuf); e->cfgbuf = 0;
        if (usb_cfg_parse(d) < 0) { cfg_failed(w, CFG_DESCRIPTOR); return 0; }
        w->phase = 0; e->step = EX_A5; return 0;
    case EX_A5:
        if (!usb_walk_request(w, d, 0, USB_REQ_SET_CONFIGURATION, d->cfg[5], 0, 0, 0)) return 0;
        if (w->error) cfg_failed(w, CFG_SET);
        else { log_device(d); e->step = EX_A6; w->iface = w->phase = 0; }
        return 0;
    case EX_A6:
        hc->devices[d->addr] = d;
        d->state = DEV_CONFIGURED;
        if (!d->cfg || w->iface == USB_DEV_IFACE_MAX) return 1;
        {
            struct usb_iface *f = &d->ifs[w->iface];
            if (f->num == 255) { w->iface++; return 0; }
            if (w->attach_failed == 2) {
                if (!usb_port_op(w, USB_RH_STATUS)) return 0;
                w->attach_failed = 0;
                if (w->error || !(w->status & 1)) e->step = EX_ERR;
                else w->iface++;
                return 0;
            }
            if (w->attach_failed) {
                f->attached = 0;
                if (!usb_class_unsetup_done(d, f)) return 0;
                if (f->cls->release) f->cls->release(d, f);
                f->cls = 0; f->sc = 0; w->attach_failed = 2; return 0;
            }
            if (!f->cls) {
                if (!hid_app_probe(w, d, f)) return 0;
                for (u32 i = 0; i < USB_CLASS_MAX && usb_class_table[i]; i++) {
                    const struct usb_class *cls = usb_class_table[i];
                    if (cls->match(d, f)) { f->cls = cls; break; }
                }
                if (!f->cls) {
                    usbp_log("[usb] addr=%u iface=%u unsupported class=%02x subclass=%02x protocol=%02x",
                             d->addr, f->num, f->class_code, f->subclass, f->protocol);
                    w->iface++; return 0;
                }
            }
            rc = f->cls->attach(d, f);
            if (rc == -USB_E_BUSY) return 0;
            if (f->cls->log)
                usbp_log(f->cls->log, hc->pci.bus, hc->pci.dev, hc->pci.fn,
                         d->addr, f->num, rc);
            if (rc < 0) { w->attach_failed = 1; return 0; }
            f->attached = 1;
            w->iface++; return 0;
        }
    default: return 0;
    }
}
