#include "sys/dev/usb/xgip_pad.c"
#include "sys/dev/usb/usb_internal.h"
#include "sys/include/usb_driver_contract.h"

static int check_classes(void)
{
    int pad = 0, kbd = 0, mouse = 0, hub = 0;
    for (u32 i = 0; i < USB_CLASS_MAX; ++i) {
        pad += usb_class_table[i] == &xgip_pad_class;
        kbd += usb_class_table[i] == &hid_kbd_class;
        mouse += usb_class_table[i] == &hid_mouse_class;
        hub += usb_class_table[i] == &usb_hub_class;
    }
    return pad == 1 && kbd == 1 && mouse == 1 && hub == 1 ? 0 : -1;
}

const struct usb_class hid_kbd_class, hid_mouse_class, usb_hub_class;

/* Independent wire examples from MS-GIPUSB and espp (see xgip_pad.c). */
static int same(const u8 *a, const u8 *b, int n)
{
    for (int i = 0; i < n; ++i)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static int lifecycle(void);

int probe(void)
{
    static const u8 power[] = {0x05, 0x20, 0x01, 0x01, 0x00};
    static const u8 led[] = {0x0a, 0x20, 0x02, 0x03, 0x00, 0x01, 0x14};
    static const u8 guide[] = {0x07, 0x30, 0x5a, 0x02, 0x01, 0x5b};
    static const u8 ack[] = {0x01, 0x20, 0x5a, 0x09, 0x00, 0x07, 0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00};
    static const u8 input_ack[] = {0x01, 0x20, 0x11, 0x09, 0x00, 0x20, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00};
    static const u8 start[] = {0x09, 0x00, 0x03, 0x09, 0x00, 0x0f, 0x00, 0x00, 0x32, 0x64, 0xff, 0x00, 0xeb};
    static const u8 weak[] = {0x09, 0x00, 0x04, 0x09, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0xeb};
    static const u8 stop[] = {0x09, 0x00, 0x05, 0x09, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    u8 out[13];
    if (xgip_power(out, 1) != 5 || !same(out, power, 5))
        return 1;
    if (xgip_led(out, 2) != 7 || !same(out, led, 7))
        return 2;
    if (xgip_ack(out, guide) != 13 || !same(out, ack, 13))
        return 3;
    if (xgip_vibration(out, 3, 32767, 65535) != 13 || !same(out, start, 13))
        return 4;
    if (xgip_vibration(out, 4, 0, 1) != 13 || !same(out, weak, 13))
        return 5;
    if (xgip_vibration(out, 5, 0, 0) != 13 || !same(out, stop, 13))
        return 6;

    u8 p[36] = {0x20, 0x00, 0x11, 0x0e, 0x00, 0x00, 0xff, 0x01, 0x00, 0x02,
                0x34, 0x12, 0xfe, 0xff, 0x01, 0x80, 0xff, 0x7f};
    IN2_Gamepad g;
    if (!xgip_input(p, 18, &g) || g.buttons || g.lt != 127 || g.rt != 128 ||
        g.lx != 4660 || g.ly != -2 || g.rx != -32767 || g.ry != 32767)
        return 7;

    static const u16 expected[] = {
        0, 0, 0x10, 0x20, 0x1000, 0x2000, 0x4000, 0x8000,
        1, 2, 4, 8, 0x100, 0x200, 0x40, 0x80
    };
    for (int i = 0; i < 16; ++i) {
        p[4] = (u8)(1u << i);
        p[5] = (1u << i) >> 8;
        if (!xgip_input(p, 18, &g) || g.buttons != expected[i])
            return 10 + i;
    }
    p[4] = p[5] = 0xff;
    p[6] = p[7] = 0;
    p[8] = 0xff;
    p[9] = 3;
    p[10] = p[12] = p[13] = 0;
    p[11] = 0x80;
    p[1] = 0x10;
    p[3] = 0x20;
    p[18] = p[35] = 0xff;
    if (!xgip_input(p, 36, &g) || g.buttons != 0xf3ff || g.lt || g.rt != 255 ||
        g.lx != -32768 || g.ly || g.rx != -32767 || g.ry != 32767)
        return 30;
    if (xgip_ack(out, p) != 13 || !same(out, input_ack, 13))
        return 8;
    if (xgip_input(p, 35, &g))
        return 31;
    p[3] = 0x0e;
    if (xgip_input(p, 17, &g) || xgip_input(p, 3, &g))
        return 32;
    p[3] = 0x0f;
    if (xgip_input(p, 36, &g))
        return 33;
    p[3] = 0x0e;
    for (int opt = 0; opt < 256; ++opt) {
        p[1] = opt;
        if (xgip_input(p, 36, &g) != (opt == 0 || opt == 0x10))
            return 34;
    }
    p[1] = 0;
    p[0] = 0x7e;
    return xgip_input(p, 18, &g) ? 35 : lifecycle();
}

static struct xgip_pad storage;
static u8 rx[64], wire[13], sent[13];
static int failure, step, bad, freed;
static void (*vibrate)(void *, u16, u16);
static void *target;

void *usbp_mem_alloc(u32 n)
{
    bad |= n != sizeof(storage);
    return failure == 1 ? 0 : &storage;
}

void usbp_mem_free(void *p)
{
    bad |= p != &storage;
    ++freed;
}

int usb_xfer_setup(struct usb_dev *d, struct usb_iface *f, const u8 *ep,
                   u32 size, struct usb_xfer *x)
{
    int in = x == &storage.in;
    bad |= f->sc != &storage || ep != d->cfg + (in ? 9 : 16) ||
           size != (in ? 64 : 13);
    x->buf.va = in ? rx : wire;
    return failure == (in ? 2 : 3) ? -USB_E_NOMEM : 0;
}

int input_src_register(u8 kind, u8 origin, u16 *generation)
{
    bad |= kind != INPUT_KIND_PAD || origin != INPUT_ORIGIN_USB;
    *generation = 513;
    return failure == 4 ? OS32_ERR_FULL : 7;
}

int in2_pad_attach(u8 dev, const IN2_PadCaps *caps,
                   void (*fn)(void *, u16, u16), void *ctx)
{
    const IN2_PadCaps expected = {
        sizeof(expected), 0, 0, 0, {0xf3ff,255,255,32767,32767,32767,32767},
        {65535,65535}, 0x45e, 0x2d1, 0, 0, 0, "Xbox GIP"
    };
    bad |= dev != 7 || !fn || ctx != &storage ||
           !same((const u8 *)caps, (const u8 *)&expected, sizeof(expected));
    vibrate = fn;
    target = ctx;
    return failure == 5 ? OS32_ERR_BUSY : failure == 8 ? OS32_ERR_INVAL : 0;
}

static int starts, armed, busy, length, reports;
static IN2_Gamepad state;
static int in_starts, ack_in, ack_reports;

void in2_pad_report_native(int slot, const IN2_Gamepad *g)
{
    bad |= slot != 0 || armed;
    state = *g;
    ++reports;
}

int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    (void)d; (void)f; (void)s; (void)b; (void)off; (void)done; (void)ctx;
    return 0;
}
int usb_xfer_start(struct usb_xfer *x)
{
    bad |= !x->done || x->ctx != &storage;
    ++starts;
    if (x == &storage.in) {
        bad |= armed || x->len != 64 || !x->short_ok;
        ++in_starts;
        armed = 1;
        return failure == 6 ? -USB_E_CTX : 0;
    }
    bad |= busy || x != &storage.out || x->len > sizeof(sent);
    busy = 1;
    length = x->len;
    kmemcpy(sent, x->buf.va, length);
    if (sent[0] == 1) {
        ack_in = in_starts;
        ack_reports = reports;
    }
    return failure == 7 ? -USB_E_BUSY : 0;
}

static void receive(int n)
{
    bad |= !armed;
    armed = 0;
    storage.in.actual = n;
    storage.in.error = n == 18 ? USB_X_SHORT : USB_X_OK;
    storage.in.done(&storage.in);
}

static void finish(void)
{
    bad |= !busy || !same(sent, wire, length);
    busy = 0;
    storage.out.done(&storage.out);
}

static int stream(struct usb_dev *d, struct usb_iface *f)
{
    const struct usb_class *c = &xgip_pad_class;
    const u8 input[] = {0x20,0x00,0x11,0x0e,0x00,0x00,0xff,0x01,0x00,0x02,
                        0x34,0x12,0xfe,0xff,0x01,0x80,0xff,0x7f};
    const u8 hello[32] = {0x02,0x20,0x12,0x1c};
    const u8 guides[] = {0x07,0x30,0x5a,0x02,0x01,0x5b,0x07,0x30,0x5b,0x02,0x01,0x5b};
    const u8 unknown[] = {0x7e,0x30,0x13,0x01,0xaa};
    const u8 led[] = {0x0a,0x20,0x02,0x03,0x00,0x01,0x14};
    const u8 ack[13] = {0x01,0x20,0x12,0x09,0x00,0x02,0x20,0x1c};
    const u8 reply[13] = {0x01,0x20,0x13,0x09,0x00,0x7e,0x20,0x01};
    u8 guide[13] = {0x01,0x20,0x5a,0x09,0x00,0x07,0x20,0x02};
    u8 power[] = {0x05,0x20,0x03,0x01,0x00};
    u8 left[] = {0x09,0x00,0x01,0x09,0x00,0x0f,0x00,0x00,0x64,0x00,0xff,0x00,0xeb};
    const u8 stop[13] = {0x09,0x00,0x02,0x09,0x00,0x0f};
#define SEND(msg, code) do { \
    c->tick(d, f, 0); \
    if (!busy || length != sizeof(msg) || !same(sent, msg, length)) return code; \
} while (0)
    vibrate(target, 0, 65535);
    kmemcpy(rx, hello, 32);
    rx[1] = 0x30;
    kmemcpy(rx + 32, input, 18);
    receive(50);
    c->tick(d, f, 0);
    if (armed || reports || starts != 2) return 50;
    finish();
    SEND(led, 51);
    if (armed || reports) return 52;
    finish();
    SEND(ack, 53);
    if (armed || reports) return 54;
    finish();
    SEND(power, 55);
    if (!armed || reports != 1 || state.buttons || state.lt != 127 || state.rt != 128 ||
        state.lx != 4660 || state.ly != -2 || state.rx != -32767 || state.ry != 32767) return 56;
    finish();
    vibrate(target, 65535, 0);
    SEND(left, 57);
    vibrate(target, 0, 0);
    c->tick(d, f, 0);
    finish();
    SEND(stop, 58);
    finish();
    kmemcpy(rx, input, 18);
    receive(18);
    if (!armed || reports != 2) return 59;
    kmemcpy(rx + 18, guides, 12);
    kmemcpy(rx + 30, input, 18);
    rx[34] = 0x10;
    receive(48);
    if (armed || reports != 3 || state.buttons) return 60;
    SEND(guide, 61);
    if (armed || reports != 3) return 62;
    finish();
    guide[2] = 0x5b;
    SEND(guide, 63);
    if (!armed || reports != 4 || state.buttons != 0x1000) return 64;
    finish();
    kmemcpy(rx, unknown, 5);
    kmemcpy(rx + 5, input, 18);
    receive(23);
    if (armed || reports != 4) return 65;
    int held = in_starts;
    SEND(reply, 66);
    if (ack_reports != 4 || ack_in != held || in_starts != held + 1) return 74;
    if (!armed || reports != 5) return 67;
    finish();
    kmemcpy(rx, input, 18);
    rx[1] = 0x40;
    receive(18);
    rx[1] = 0;
    receive(17);
    if (!armed || reports != 5) return 68;
    kmemcpy(rx, hello, 32);
    kmemcpy(rx + 32, input, 18);
    for (int i = 4; i <= 258; ++i) {
        receive(i == 4 ? 50 : 32);
        if (armed || reports != (i == 4 ? 5 : 6)) return 69;
        power[2] = i > 255 ? i - 255 : i;
        SEND(power, 70);
        if (!armed || reports != 6) return 71;
        finish();
        vibrate(target, 65535, 0);
        left[2] = i > 256 ? i - 256 : i - 1;
        SEND(left, 72);
        finish();
    }
#undef SEND
    c->tick(d, f, 0);
    /* Detach with both ACK and repeat Power still queued. */
    kmemcpy(rx, hello, 32);
    rx[1] = 0x30;
    receive(32);
    if (armed || !storage.ack || !storage.power) return 75;
    return busy || bad ? 73 : 0;
}

void in2_pad_detach(int slot)
{
    bad |= slot != 0 || !storage.stopped || storage.pending;
    step = step * 10 + 1;
}

void input_src_release(u8 dev, u16 generation)
{
    bad |= dev != 7 || generation != 513;
    step = step * 10 + 2;
}

void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f)
{
    bad |= !d || f->sc != &storage;
    step = step * 10 + 3;
}

void usb_xfer_unsetup_begin(struct usb_xfer *x)
{
    step = step * 10 + (x == &storage.in ? 4 : 5);
}

static int lifecycle(void)
{
    u8 cfg[] = {9,4,2,0,2,255,71,208,0, 7,5,129,3,64,0,4, 7,5,2,3,64,0,4};
    struct usb_dev d = {.speed = USB_SPEED_FULL, .cfg = cfg, .cfg_len = sizeof(cfg),
                        .ddesc = {[8] = 0x5e,4,0xd1,2}};
    struct usb_iface f = {.num = 2, .class_code = 255, .subclass = 71, .protocol = 208};
    const struct usb_class *c = &xgip_pad_class;
    const struct usb_class *cls;
    if (xgip_module_init(&cls)) return 46;
    usb_class_register(cls);
    if (usbkbd_module_init(&cls)) return 46;
    usb_class_register(cls);
    if (usbmouse_module_init(&cls)) return 46;
    usb_class_register(cls);
    if (check_classes() || !c->tick) return 46;
    const u16 excluded[] = {0x02ea, 0x0b00, 0x0b05, 0x0b12};
    for (int i = 0; i < 4; ++i) {
        d.ddesc[10] = excluded[i];
        d.ddesc[11] = excluded[i] >> 8;
        if (c->match(&d, &f)) return 47;
    }
    d.ddesc[10] = 0xd1;
    d.ddesc[11] = 0x02;
    for (int off = 13; off <= 20; off += 7) {
        cfg[off] = 32;
        if (c->match(&d, &f)) return 48;
        cfg[off] = 64;
    }
    const u8 classes[][3] = {{0xff,0x5d,0x01}, {0x03,0x01,0x01}, {0xff,0x47,0xd0}};
    for (int i = 0; i < 3; ++i) {
        f.class_code = cfg[5] = classes[i][0];
        f.subclass = cfg[6] = classes[i][1];
        f.protocol = cfg[7] = classes[i][2];
        if (c->match(&d, &f) != (i != 1)) return 49;
    }
    u8 *fields[] = {d.ddesc+8, d.ddesc+10, &d.speed, &f.alt, &f.num, &f.protocol,
                    &f.class_code, &f.subclass, cfg+12, cfg+13, cfg+19, cfg+20, cfg+18};
    for (unsigned i = 0; i < sizeof(fields)/sizeof(*fields); ++i) {
        *fields[i] ^= i == 12 ? 128 : 1;
        if (c->match(&d, &f)) return 37;
        *fields[i] ^= i == 12 ? 128 : 1;
    }
    u8 split[32];
    kmemcpy(split, cfg, 16);
    kmemcpy(split + 16, cfg, 9);
    kmemcpy(split + 25, cfg + 16, 7);
    d.cfg = split;
    d.cfg_len = sizeof(split);
    split[18] = 3;
    if (c->match(&d, &f)) return 44;
    split[18] = 2;
    split[19] = 1;
    if (c->match(&d, &f)) return 45;
    d.cfg = cfg;
    d.cfg_len = sizeof(cfg);

    const int errors[] = {0, USB_E_NOMEM, USB_E_NOMEM, USB_E_NOMEM, USB_E_NOMEM,
                          USB_E_NOMEM, USB_E_CTX, USB_E_INVAL, USB_E_INVAL};
    const int order[] = {12345,0,3,34,345,2345,12345,12345,2345};
    for (int i = 8; i >= -1; --i) {
        failure = i < 0 ? 0 : i;
        step = starts = freed = armed = busy = 0;
        if (c->attach(&d, &f) != -errors[failure]) return 38;
        if (!failure) {
            const u8 power[] = {0x05,0x20,0x01,0x01,0x00};
            if (starts != 2 || !same(sent, power, 5) || storage.pending ||
                !storage.sending || storage.vib_seq != 1) return 39;
            if (!i) {
                int rc = stream(&d, &f);
                if (rc) return rc;
            } else {
                c->gone(&d, &f);
                if (step != 12 || freed) return 41;
            }
            vibrate(target, 12, 34);
            int before = starts, notified = reports;
            c->detach(&d, &f);
            if (storage.ack || storage.power) return 76;
            storage.in.done(&storage.in);
            storage.out.done(&storage.out);
            c->tick(&d, &f, 0);
            if (starts != before || reports != notified || storage.pending) return 40;
        }
        if (bad || step != order[failure] || freed) return 42;
        c->release(&d, &f);
        if (f.sc || freed != (failure != 1) || bad) return 43;
    }
    return 0;
}
