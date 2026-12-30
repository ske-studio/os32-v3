/* Low speed composite interface, control replies and OHCI TD completions. */
#include "sys/dev/usb/usb_walk.h"
#include "sys/dev/usb/ohci_internal.h"
#include "sys/dev/usb/hid_report.h"
#include "usb_input.h"
#include "in2_int.h"
#include "../fail.h"
#include "keymap.h"

static u8 config[] = {
    9,2,41,0,1,1,0,128,50, 9,4,3,0,2,3,1,1,0,
    9,0x21,0x11,1,0,1,0x22,0,0, 7,5,2,3,8,0,4, 7,5,0x81,3,8,0,4
};
static const u8 kbd_desc[] = {
    5,1,9,6,0xa1,1,0x85,1,5,7,0x15,0,0x25,1,0x75,1,0x95,8,0x19,224,0x29,231,0x81,2,
    0x75,8,0x95,8,0x15,4,0x25,8,0x19,0,0x29,4,0x81,0,
    0x85,2,0x95,1,0x15,0,0x25,1,
    9,6,0xa1,0x80,0x75,1,0xa1,0,9,6,0x81,2,0xc0,0xc0,9,5,0x81,2,
    0x85,3,0x75,8,0x95,2,0x15,1,0x25,4,0x19,1,0x29,4,0x81,0,0xc0,
};
static const u8 mouse_desc[] = {
    5,1,9,2,0xa1,1,0x85,4,5,9,0x15,0,0x25,1,0x75,1,0x95,6,0x19,1,0x29,6,0x81,2,
    0x95,2,0x81,1,5,1,0x75,8,0x95,3,0x15,129,0x25,127,9,48,9,49,9,56,0x81,6,
    0x85,5,5,9,0x15,0,0x25,1,0x75,1,0x95,1,9,1,0x81,2,
    0x85,6,5,1,0x17,0,0,0,128,0x27,255,255,255,127,0x75,32,9,48,0x81,6,
    0x85,7,9,56,0x81,2, /* absolute Wheel */
    0x85,8,9,56,0x81,6,0xc0
};
static u8 descriptor[sizeof kbd_desc + sizeof mouse_desc];
static int unsupported;
static int bad, failure, sources, starts, blocks, controls, events, buffers;
static int keys[16], dx, dy, buttons, repeats, cancelled;
static struct usb_ctrl_req pending;
static int used[4];
static u32 pool[4][2048];
static u8 dma[USB_CFG_MAX];
static struct usb_hc hc;
static struct ohci_td_hw hw;
static struct ohci_ed_hw head;
static struct ohci_ed ed;
static struct ohci_td td = {.hw = &hw, .stage = TD_DATA, .len = 32};
static struct ohci_xp xp;
static u16 frame_no;
unsigned input_test_irq;

u32 in2_time_ms(void) { return frame_no; }
int input_src_register(u8 kind, u8 origin, u16 *gen)
{
    if (failure == 2) return -USB_E_BUSY;
    *gen = 9;
    return ++sources;
}
void input_src_release(u8 dev, u16 gen) { bad |= gen != 9 || --sources < 0; }
int km_source_bind(u8 src, u16 gen, u16 map) { return 0; }
u8 input_held_key(u8 src, u16 code) { return 0; }
int input_key_pressed(u8 sc) { return 0; }
void ring3_abort_request(void) {}
int input_capture_key(const KmKey *key)
{
    if (key->repeat) { bad |= key->keycode != 4; ++repeats; }
    else keys[events++] = key->down ? key->keycode : -key->keycode;
    return 0;
}
static int wheels, delta;
u8 pointer_buttons_locked(void) { return buttons; }
void pointer_position_locked(i16 *x, i16 *y) { *x = *y = 0; }
int input_capture(const InputEvent *e)
{
    if (e->type == INPUT_EVENT_MOVE) { dx = e->x; dy = e->y; }
    else if (e->type == INPUT_EVENT_WHEEL) {
        bad |= e->generation != 9 || e->time_ms != frame_no;
        delta = e->x;
        mouse_ext_wheel(e->x);
        ++wheels;
    }
    else { buttons = e->buttons; ++events; }
    return 0;
}
void *usbp_mem_alloc(u32 size)
{
    if (failure == 1 && controls == 4) return 0;
    if (size > sizeof(pool[0])) __builtin_trap();
    for (int i = 0; i < 4; ++i) {
        if (used[i]) continue;
        used[i] = 1;
        ++blocks;
        return pool[i];
    }
    __builtin_trap();
}
void usbp_mem_free(void *p)
{
    for (int i = 0; i < 4; ++i) {
        if (p != pool[i] || !used[i]) continue;
        used[i] = 0;
        --blocks;
        return;
    }
    __builtin_trap();
}

static int buf_alloc(struct usb_hc *h, u32 n, u32 align, struct usb_dma *b)
{
    if (failure == 5 && controls == 4) return -USB_E_NOMEM;
    bad |= buffers++ != 0;
    *b = (struct usb_dma){.size = n, .va = dma};
    return 0;
}
static void buf_free(struct usb_hc *h, struct usb_dma *b)
{
    bad |= !b->va || --buffers != 0;
    b->va = 0;
}
void usbp_dma_sync(struct usb_dma *b, u32 off, u32 len, int dir) {}
void usbp_log(const char *fmt, ...)
{
    if (!kstrcmp(fmt, "[usb] addr=%u iface=%u unsupported class=%02x subclass=%02x protocol=%02x"))
        ++unsupported;
}
u32 usbp_ms(void) { return frame_no; }
void usb_hc_dead(struct usb_hc *h, u32 why) { __builtin_trap(); }
void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f) { if (f == d->ifs) ++cancelled; }
int usb_ctrl_owner_drained(struct usb_dev *d, struct usb_iface *f) { return !pending.done; }
int usb_port_op(struct usb_walk *w, u8 op) { w->status = 1; return 1; }
int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    static const u8 device[18] = {18,1,0,2,0,0,0,8};
    int n = le16_rd(s->length);
    struct usb_ctrl_req r = {.ctx = ctx, .actual = n, .setup = *s};
    if (++controls <= 4) {
        if (s->request == USB_REQ_GET_DESCRIPTOR)
            kmemcpy(b->va, s->value[1] == USB_DESC_DEVICE ? device : config, n);
    } else {
        bad |= le16_rd(s->index) != 3;
        if (controls == 5 || (!config[15] && controls == 6)) {
            bad |= s->type != 0x81 || s->request != 6 || le16_rd(s->value) != 0x2200 ||
                   n != config[25] || !b;
            if (failure == 6) return -USB_E_BUSY;
            if (failure == 7) { pending = r; pending.done = done; return 0; }
            kmemcpy(b->va, descriptor, n);
            if (failure == 8) --r.actual;
        } else {
            bad |= s->type != 0x21 || n || s->request != (controls == 6 ? 11 : 10) ||
                   le16_rd(s->value) != (controls == 6 && failure != 8);
            if (failure == 9 || controls == 7) r.error = USB_X_STALL;
        }
    }
    done(&r);
    return 0;
}
static u16 frame(struct usb_hc *h) { return frame_no; }
static int alloc(struct usb_hc *h, struct usb_xfer *x) { return 0; }
static void release(struct usb_hc *h, struct usb_xfer *x) {}
static int enter(struct usb_hc *h, struct usb_xfer *x)
{
    bad |= x->pipe.ep != 0x81 || x->pipe.mps != 8 || x->len != (config[25] == sizeof mouse_desc ? 5 : failure == 8 ? 8 : 10) || !x->short_ok;
    ++starts;
    td.len = x->len;
    xp = (struct ohci_xp){.ed = &head, .pipe = &x->pipe, .cur = &td, .last = &td};
    xp.sets[x->curr_set].ed = &ed;
    x->hcpriv = &xp;
    return failure == 4 ? -USB_E_BUSY : 0;
}
void ohci_xfer_close_done(struct usb_hc *h, struct usb_xfer *x) { usb_xfer_notify(x); }
static void send(const u8 *p, unsigned n)
{
    int before = starts;
    kmemcpy(dma, p, n);
    dma_le32_put(&hw.be, 100 + td.len - 1);
    dma_le32_put(&hw.cbp, n == td.len ? 0 : 100 + n);
    ohci_scan(&hc, 1);
    usb_xfer_callbacks(&hc);
    bad |= !hc.active || starts != before + 1;
}
static int keyboard(struct usb_dev *d, struct usb_iface *f)
{
    u8 a[] = {1,2,8,4,4,4,4,4,4,4};
    send(a, 10);
    if (events != 2 || keys[0] != 225 || keys[1] != 4) return 11;
    a[1] = 0;
    for (a[2] = 5; a[2] <= 7; ++a[2]) send(a, 10);
    send((u8[]){99,0}, 2);
    send(a, 9);
    if (events != 2) return 12;
    f->cls->tick(d, f, frame_no + 499);
    if (repeats) return 13;
    f->cls->tick(d, f, frame_no + 500);
    f->cls->tick(d, f, frame_no + 529);
    if (repeats != 1) return 14;
    f->cls->tick(d, f, frame_no + 530);
    if (repeats != 2) return 15;
    send((u8[]){2,1}, 2);
    if (events != 2) return 20;
    send((u8[]){2,3}, 2);
    if (events != 3 || keys[2] != 5) return 16;
    a[2] = 4;
    send(a, 10);
    if (events != 5 || keys[3] != -225 || keys[4] != -4) return 17;
    send((u8[]){3,4,0}, 3);
    send((u8[]){3,0,0}, 3);
    if (events != 7 || keys[5] != 4 || keys[6] != -4) return 18;
    send((u8[]){4,7,1,1,1}, 5);
    send((u8[]){3,4,0}, 3);
    return events == 8 && keys[7] == 4 ? 0 : 19;
}
static int mouse(void)
{
    i16 x, y, mx, my;
    u8 legacy;
    wheels = 0;
    /* Each enumeration starts with fresh observations. */
    (void)mouse_ext_read_wheel();
    (void)mouse_ext_read_wm_wheel();
    send((u8[]){4,255,255,2,1}, 5);
    if (events != 1 || dx != -1 || dy != 2 || buttons != 31 || wheels != 1 || delta != 1) return 21;
    if (mouse_ext_read_wheel() != 1 || mouse_ext_read_wm_wheel() != 1)
        FAIL("wm wheel not accumulated");
    mouse_legacy_snapshot(&mx, &my, &legacy, &x, &y);
    if (legacy != 7) return 26;
    send((u8[]){4,31,0,0,255}, 5);
    if (wheels != 2 || delta != -1) return 27;
    if (mouse_ext_read_wm_wheel() != -1 || mouse_ext_read_wheel() != -1)
        FAIL("app wheel lost after wm read");
    send((u8[]){7,1,0,0,0}, 5);
    if (wheels != 2) return 28;
    send((u8[]){8,0,0,0,128}, 5);
    if (wheels != 3 || delta != -32768) return 29;
    send((u8[]){8,255,255,255,127}, 5);
    if (wheels != 4 || delta != 32767) return 30;
    send((u8[]){2,1}, 2);
    if (events != 1) return 22;
    send((u8[]){5,1}, 2);
    send((u8[]){4,0,0,0,0}, 5);
    if (events != 2 || buttons != 1 || wheels != 4) return 23;
    send((u8[]){6,0,0,0,128}, 5);
    if (events != 3 || dx != -32768 || dy || buttons != 1) return 24;
    send((u8[]){6,255,255,255,127}, 5);
    return events == 4 && dx == 32767 ? 0 : 25;
}
static void service(void)
{
    frame_no += 2;
    usb_xfer_service(&hc);
    usb_xfer_callbacks(&hc);
}
static int closed, returned;
static void close_in(struct usb_hc *h, struct usb_xfer *x)
{
    bad |= x != h->active || x->error != USB_X_CANCELLED;
    ++closed;
}
struct usb_dev **usb_port_child(struct usb_hc *h, struct usb_dev *parent, u8 port)
{
    return h->root_child;
}
int usb_hub_children_done(struct usb_dev *d) { return 1; }
void usb_dev_return(struct usb_dev *d)
{
    bad |= hc.root_child[0] || hc.devices[1];
    ++returned;
}

enum hid_case { BOOT, KBD_ONLY, MOUSE_ONLY, VENDOR, BOTH };
static int enumerate(int proto, enum hid_case test)
{
    static const struct usb_hc_ops ops = {
        .buf_alloc = buf_alloc, .buf_free = buf_free,
        .frame = frame, .xfer_alloc = alloc,
        .xfer_free = release, .xfer_enter = enter, .xfer_close = close_in};
    struct usb_dev d = {.hc = &hc, .speed = USB_SPEED_LOW, .addr = 1};
    struct usb_walk w = {.hc = &hc, .scratch.va = dma};
    struct usb_iface *f = d.ifs;
    hc = (struct usb_hc){.ops = &ops, .state = HC_RUNNING,
                         .explore = {.step = EX_A2, .child = &d}};
    controls = starts = events = repeats = cancelled = closed = returned = 0;
    unsupported = 0;
    config[15] = test == BOOT;
    config[16] = test == BOOT ? proto : 0;
    config[19] = failure == 10 ? 0x30 : 0x21;
    unsigned len = 0;
    if (test == VENDOR) {
        static const u8 vendor[] = {6,0,255,9,1,0xa1,1,0x75,8,0x95,1,9,2,0x81,2,0xc0};
        kmemcpy(descriptor, vendor, sizeof vendor);
        len = sizeof vendor;
    } else {
        if (test != MOUSE_ONLY) {
            kmemcpy(descriptor, kbd_desc, sizeof kbd_desc);
            len = sizeof kbd_desc;
        }
        if (test != KBD_ONLY) {
            kmemcpy(descriptor + len, mouse_desc, sizeof mouse_desc);
            len += sizeof mouse_desc;
        }
    }
    config[25] = len;
    int kind = proto == 1 ? USBP_INPUT_KBD : USBP_INPUT_MOUSE;
    if (failure == 3)
        for (int i = 1; i <= 4; ++i) if (usbp_input_src_alloc(kind) != i) return 1;
    for (int i = 0; !usb_enum_step(&w); ++i) {
        if (i > 80) return 2;
        if (pending.done) break;
        service();
    }
    if (failure == 3)
        for (int i = 1; i <= 4; ++i) usbp_input_release(kind, i);
    if (failure == 7 && !pending.done) return 57;
    if (test == VENDOR) {
        if (unsupported != 1 || controls != 5 || f->cls || f->attached || starts) return 40;
        usbp_mem_free(d.cfg);
    } else if (failure && failure != 9 && !(failure == 8 && proto == 1) && !pending.done) {
        if (f->attached || f->sc || hc.active || starts != (failure == 4)) return 50 + failure;
        usbp_mem_free(d.cfg);
    } else {
        int active = !pending.done;
        if (active) {
            if (unsupported || !f->attached || starts != 1 || controls != (proto == 1 ? 7 : 6)) return 6;
        }
        if (!failure) {
            int rc = proto == 1 ? keyboard(&d, f) : mouse();
            if (rc) return rc;
        }
        int before = starts, requests = controls;
        if (!!hc.active != active) return 7;
        hc.root_child[0] = hc.devices[1] = &d;
        d.ctrl.dev = &d;
        usb_free_device_begin(&d);
        for (int i = 0; !usb_free_device_step(&d); ++i) {
            if (i > 80) return 8;
            if (cancelled && pending.done) {
                if (sources || !buffers || !f->sc || usb_class_unsetup_done(&d, f)) return 3;
                pending.error = USB_X_CANCELLED;
                pending.done(&pending);
                pending.done = 0;
                if (!buffers || !usb_class_unsetup_done(&d, f)) return 4;
            }
            if (closed && f->cls && f->cls->tick) f->cls->tick(&d, f, frame_no + 1000);
            service();
        }
        if (cancelled != 1 || closed != active || returned != 1 || hc.active ||
            starts != before || controls != requests || (!failure && proto == 1 && repeats != 2))
            return 9;
    }
    return bad || blocks || buffers || sources ? 10 : 0;
}
static int ignore(struct usb_dev *d, struct usb_iface *f) { return 0; }
const struct usb_class usb_hub_class = {.match = ignore};
static int sample(void *out, u32 usage, long long value, u32 flags)
{
    int *count = out;
    return flags == (2u | (u32)*count << 16) && usage == 0x70004u + (*count)++ && value == -2;
}
static int parser(void)
{
    static struct hid_report r;
    static const u8 mixed[] = {
        5,1,9,6,0xa1,1,5,7,0x85,1,0x75,3,0x95,1,0x81,1,0x91,2,
        0xa4,0x85,2,0x75,8,0x81,1,0xb4,0x15,128,0x25,127,0x75,8,0x95,3,
        0x0b,4,0,7,0,0x19,5,0x29,6,0x81,2,0xc0
    };
    int count = 0;
    if (!hid_parse(&r, mixed, sizeof mixed, HID_KEYBOARD) || r.ids != 2 ||
        r.bits[0] != 27 || r.bits[1] != 8 || r.field[0].bit != 3 || r.length != 5 ||
        hid_read(&r, (u8[]){1,240,247,247,7}, 5, sample, &count) != 0 || count != 3) return 31;
    if (hid_parse(&r, mixed, sizeof mixed - 1, HID_KEYBOARD) ||
        hid_parse(&r, mixed, sizeof mixed, HID_MOUSE)) return 39;
    /* Exceeding any bound must invalidate even a valid prefix. */
    for (int over = 0; over <= 1; ++over) {
        u8 buf[512] = {5,1,9,6,0xa1,1,5,7,0x75,1,0x95,1};
        for (int test = 0; test < 7; ++test) {
            unsigned n = 12;
#define PUT(...) do { const u8 bytes[] = {__VA_ARGS__}; \
    kmemcpy(buf + n, bytes, sizeof bytes); n += sizeof bytes; } while (0)
            if (test == 0)
                for (int i = 1; i <= 16 + over; ++i) PUT(0x85,i,9,4,0x81,2);
            if (test == 1) {
                for (int i = 0; i < 7 + over; ++i) PUT(0xa1,0);
                PUT(9,4,0x81,2);
                for (int i = 0; i < 7 + over; ++i) PUT(0xc0);
            }
            if (test == 2) {
                for (int i = 0; i < 4 + over; ++i) PUT(0xa4);
                for (int i = 0; i < 4 + over; ++i) PUT(0xb4);
                PUT(9,4,0x81,2);
            }
            if (test == 3)
                for (int i = 0; i < 64 + over; ++i) PUT(9,4,0x81,2);
            if (test == 4) PUT(0x19,0,0x2a,over ? 0 : 255,over ? 2 : 1,0x81,0);
            if (test == 5) PUT(0x75,32+over,9,4,0x81,2);
            if (test == 6) PUT(0x85,1,0x75,8,0x95,63+over,9,4,0x81,2);
            PUT(0xc0);
#undef PUT
            if (hid_parse(&r, buf, n, HID_KEYBOARD) == over) return 32 + test;
        }
    }
    return 0;
}
int probe(void)
{
    usb_class_register(&hid_kbd_class);
    usb_class_register(&hid_mouse_class);
    int result = parser();
    if (result) return result;
    for (int proto = 1; proto <= 2; ++proto) {
        for (failure = 10; failure >= 0; --failure) {
            int rc = enumerate(proto, BOOT);
            if (rc) return rc;
        }
        failure = 0;
        int rc = enumerate(proto, BOOT);
        if (rc) return rc;
    }
    for (enum hid_case test = KBD_ONLY; test <= BOTH; ++test) {
        int rc = enumerate(test == MOUSE_ONLY ? 2 : 1, test);
        if (rc) return rc;
    }
    return 0;
}
