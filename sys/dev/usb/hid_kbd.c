#include "sys/dev/usb/hid_boot.h"
#include "sys/hal/input/usb_input.h"
struct hid_kbd {
    struct hid_boot boot;
    u8 prev[32], held[HID_IDS][32];
    u16 repeat;
    u32 deadline;
};
static int key(void *out, u32 usage, long long value, u32 flags)
{
    u8 *now = out;
    (void)flags;
    if (!value || usage <= 0x70000 || usage > 0x700ff) return 1;
    usage &= 255;
    if (usage <= 3) return 0;
    now[usage >> 3] |= 1u << (usage & 7);
    return 1;
}
static void kbd_done(struct usb_xfer *x)
{
    struct hid_kbd *s = x->ctx;
    u8 now[32] = {0};
    if (s->boot.stopped || (x->error != USB_X_OK && x->error != USB_X_SHORT)) return;
    int id = hid_read(&s->boot.report, x->buf.va, x->actual, key, now);
    if (id >= 0) {
        kmemcpy(s->held[id], now, sizeof(now));
        for (unsigned j = 0; j < s->boot.report.ids; ++j)
            for (unsigned i = 0; i < sizeof(now); ++i) now[i] |= s->held[j][i];
        for (unsigned order = 0; order < 3; ++order) {
            for (unsigned i = 0; i < 256; ++i) {
                unsigned bit = 1u << (i & 7);
                if (!((s->prev[i >> 3] ^ now[i >> 3]) & bit) ||
                    hid_kbd_order(i) != order) continue;
                int down = !!(now[i >> 3] & bit);
                usb_input_usage(s->boot.iface->src, i, down, 0);
                if (down && hid_kbd_repeatable(i)) {
                    s->repeat = i;
                    s->deadline = usbp_ms() + 500;
                } else if (!down && s->repeat == i) {
                    s->repeat = 0xffff;
                }
            }
        }
        for (unsigned i = 0; i < sizeof(now); ++i) s->prev[i] = now[i];
    }
    (void)usb_xfer_start(x);
}
static void hid_input_release(struct hid_boot *b)
{
    usbp_input_release(USBP_INPUT_KBD, b->iface->src);
}
static int kbd_match(struct usb_dev *d, struct usb_iface *f)
{
    return hid_match(d, f, USB_HID_PROTOCOL_KBD, 6);
}
static int kbd_attach(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_kbd *s = f->sc;
    if (!s) {
        int src;
        s = usbp_mem_alloc(sizeof(*s));
        if (!s) return -USB_E_NOMEM;
        kmemset(s, 0, sizeof(*s));
        src = usbp_input_src_alloc(USBP_INPUT_KBD);
        if (src < 0) { usbp_mem_free(s); return -USB_E_NOMEM; }
        f->src = src;
        f->sc = s;
        s->boot.dev = d;
        s->boot.iface = f;
        s->boot.app = 6;
        s->repeat = 0xffff;
    }
    return hid_progress(&s->boot, 1, kbd_done);
}
static void kbd_tick(struct usb_dev *d, struct usb_iface *f, u32 now)
{
    struct hid_kbd *s = f->sc;
    (void)d;
    if (s && !s->boot.stopped && s->repeat != 0xffff &&
        hid_kbd_repeatable(s->repeat) && (i32)(now - s->deadline) >= 0) {
        usb_input_usage(f->src, s->repeat, 1, 1);
        s->deadline = now + 30;
    }
}
const struct usb_class hid_kbd_class = {
    .log = "[usb] HID kbd %u:%u.%u addr=%u iface=%u rc=%d",
    .match = kbd_match, .attach = kbd_attach, .detach = hid_detach,
    .gone = hid_gone, .tick = kbd_tick, .release = hid_release
};
