#include "sys/dev/usb/hid_boot.h"
struct hid_mouse {
    struct hid_boot boot;
    u8 held[HID_IDS], prev;
};
struct motion { i16 x, y, wheel; u8 buttons; };
static int motion(void *out, u32 usage, long long value, u32 flags)
{
    struct motion *m = out;
    if (value && usage >= 0x90001 && usage <= 0x90005)
        m->buttons |= 1u << (usage - 0x90001);
    i16 delta = value < -32768 ? -32768 : value > 32767 ? 32767 : value;
    if (usage == 0x10038 && (flags & HID_VARIABLE) && (flags & HID_RELATIVE))
        m->wheel = delta;
    if (flags & HID_RELATIVE) {
        if (usage == 0x10030) m->x = delta;
        if (usage == 0x10031) m->y = delta;
    }
    return 1;
}
static void mouse_done(struct usb_xfer *x)
{
    struct hid_mouse *s = x->ctx;
    struct motion m = {0};
    if (s->boot.stopped || (x->error != USB_X_OK && x->error != USB_X_SHORT)) return;
    int id = hid_read(&s->boot.report, x->buf.va, x->actual, motion, &m);
    if (id >= 0) {
        s->held[id] = m.buttons;
        for (unsigned i = 0; i < s->boot.report.ids; ++i) m.buttons |= s->held[i];
        if (m.x || m.y || m.buttons != s->prev)
            usbp_input_mouse(s->boot.iface->src, m.x, m.y, m.buttons);
        if (m.wheel) usbp_input_wheel(s->boot.iface->src, m.wheel);
        s->prev = m.buttons;
    }
    (void)usb_xfer_start(x);
}
static void hid_input_release(struct hid_boot *b)
{
    usbp_input_release(USBP_INPUT_MOUSE, b->iface->src);
}
static int mouse_match(struct usb_dev *d, struct usb_iface *f)
{
    return hid_match(d, f, USB_HID_PROTOCOL_MOUSE, 2);
}
static int mouse_attach(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_boot *b = f->sc;
    if (!b) {
        int src;
        b = usbp_mem_alloc(sizeof(struct hid_mouse));
        if (!b) return -USB_E_NOMEM;
        kmemset(b, 0, sizeof(struct hid_mouse));
        src = usbp_input_src_alloc(USBP_INPUT_MOUSE);
        if (src < 0) { usbp_mem_free(b); return -USB_E_NOMEM; }
        f->src = src;
        f->sc = b;
        b->dev = d;
        b->iface = f;
        b->app = 2;
    }
    return hid_progress(b, 2, mouse_done);
}
const struct usb_class hid_mouse_class = {
    .log = "[usb] HID %u:%u.%u addr=%u iface=%u rc=%d",
    .match = mouse_match, .attach = mouse_attach, .detach = hid_detach,
    .gone = hid_gone, .tick = 0, .release = hid_release
};
