#include "sys/dev/usb/xgip_pad.c"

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
    static const u8 power[] = {5, 0x20, 1, 1, 0};
    static const u8 led[] = {10, 0x20, 2, 3, 0, 1, 0x14};
    static const u8 guide[] = {7, 0x30, 0x5a, 2, 1, 0x5b};
    static const u8 ack[] = {1, 0x20, 0x5a, 9, 0, 7, 0x20, 2, 0, 0, 0, 0, 0};
    static const u8 input_ack[] = {1, 0x20, 0x11, 9, 0, 0x20, 0, 0x20, 0, 0, 0, 0, 0};
    static const u8 start[] = {9, 0, 3, 9, 0, 15, 0, 0, 50, 100, 255, 0, 235};
    static const u8 weak[] = {9, 0, 4, 9, 0, 15, 0, 0, 0, 0, 255, 0, 235};
    static const u8 stop[] = {9, 0, 5, 9, 0, 15, 0, 0, 0, 0, 0, 0, 0};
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

    u8 p[36] = {0x20, 0, 0x11, 0x0e, 0, 0, 0xff, 1, 0, 2,
                0x34, 0x12, 0xfe, 0xff, 1, 0x80, 0xff, 0x7f};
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
static u8 wire[13], sent[5];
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
    x->buf.va = in ? 0 : wire;
    return failure == (in ? 2 : 3) ? -USB_E_BUSY : 0;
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

static int starts;
int usb_xfer_start(struct usb_xfer *x)
{
    bad |= !x->done || x->ctx != &storage;
    if (++starts == 1) {
        bad |= x != &storage.in || x->len != 64 || !x->short_ok;
        return failure == 6 ? -USB_E_CTX : 0;
    }
    bad |= x != &storage.out || x->len != 5 || starts != 2;
    kmemcpy(sent, x->buf.va, 5);
    return failure == 7 ? -USB_E_BUSY : 0;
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
    if (!c->match(&d, &f)) return 36;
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

    const int errors[] = {0, USB_E_NOMEM, USB_E_INVAL, USB_E_INVAL, USB_E_NOMEM,
                          USB_E_NOMEM, USB_E_CTX, USB_E_INVAL, USB_E_INVAL};
    const int order[] = {12345,0,3,34,345,2345,12345,12345,2345};
    for (int i = 8; i >= -1; --i) {
        failure = i < 0 ? 0 : i;
        step = starts = freed = 0;
        if (c->attach(&d, &f) != -errors[failure]) return 38;
        if (!failure) {
            const u8 power[] = {5,32,1,1,0};
            if (starts != 2 || !same(sent, power, 5) || storage.pending ||
                !storage.sending || storage.vib_seq != 1) return 39;
            storage.in.done(&storage.in);
            storage.out.done(&storage.out);
            vibrate(target, 12, 34);
            if (storage.sending || !storage.pending || storage.left != 12 ||
                storage.right != 34 || starts != 2) return 40;
            if (i < 0) {
                c->gone(&d, &f);
                if (step != 12 || freed) return 41;
            }
            c->detach(&d, &f);
        }
        if (bad || step != order[failure] || freed) return 42;
        c->release(&d, &f);
        if (f.sc || freed != (failure != 1) || bad) return 43;
    }
    return 0;
}
