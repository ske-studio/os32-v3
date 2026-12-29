#include "sys/dev/usb/usb_internal.h"
#include "sys/hal/input/in2_int.h"
#include "usb_driver_contract.h"

/* USB HID 1.11 §6.2.2 に沿う F310 D 形の自作例。実物ではない。 */
static u8 gamepad[] = {
    5,1, 9,5, 0xa1,1,
    9,0x30, 9,0x31, 9,0x32, 9,0x35, 0x15,0x80, 0x25,127,
    0x75,8, 0x95,4, 0x81,2,
    9,0x39, 0x15,0, 0x25,7, 0x75,4, 0x95,1, 0x81,2,
    5,9, 0x19,1, 0x29,12, 0x25,1, 0x75,1, 0x95,12, 0x81,2, 0xc0
};
static u8 joystick[] = {
    5,1, 9,4, 0xa1,1,
    0x85,3, 5,9, 9,1, 0x15,0, 0x25,1, 0x75,8, 0x95,1, 0x81,2,
    0x85,9, 5,1, 9,0x39, 0x15,1, 0x25,4, 0x81,2,
    9,0x30, 0x15,0, 0x25,127, 0x81,2, 0xc0
};
/* 1234:5678 revision 0102 maps button 0 to B alone. */
const u8 pad2_table[76] = {
    'P','M','A','P', 1,0,64,0, 1,0,0,0, 0x34,0x12,0x78,0x56,2,1,
    [12 + 8 + 13] = 0x20
};

static u32 storage[2048];
static int live, reports, starts, error;
static IN2_PadCaps caps;
static IN2_Gamepad state;
static struct usb_xfer *stream;
static struct usb_ctrl_req req;

void usbp_log(const char *fmt, ...) { (void)fmt; }
void *usbp_mem_alloc(u32 size)
{
    if (live || size > sizeof(storage)) return 0;
    live = 1;
    return storage;
}
void usbp_mem_free(void *p)
{
    if (live != 1 || p != storage) error = 1;
    live = 0;
}
int input_src_register(u8 kind, u8 origin, u16 *gen)
{
    if (live != 1 || kind != INPUT_KIND_PAD || origin != INPUT_ORIGIN_USB) error = 1;
    live = 2;
    *gen = 77;
    return 6;
}
void input_src_release(u8 src, u16 gen)
{
    if (live != 2 || src != 6 || gen != 77) error = 1;
    live = 1;
}
int in2_pad_attach(u8 dev, const IN2_PadCaps *c, void (*rumble)(void *, u16, u16), void *ctx)
{
    if (live != 2 || dev != 6 || rumble || ctx != storage) error = 1;
    caps = *c;
    live = 3;
    return 2;
}
void in2_pad_detach(int slot)
{
    if (live != 3 || slot != 2) error = 1;
    live = 2;
}
void in2_pad_report_native(int slot, const IN2_Gamepad *g)
{
    if (live != 3 || slot != 2) error = 1;
    state = *g;
    ++reports;
}

static int alloc_buf(struct usb_hc *hc, u32 size, u32 align, struct usb_dma *b)
{
    static u8 data[USB_CFG_MAX];
    b->va = data;
    return 0;
}
static void free_buf(struct usb_hc *hc, struct usb_dma *b) { b->va = 0; }
int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    req = (struct usb_ctrl_req){ .setup = *s, .buf = b, .done = done, .ctx = ctx };
    return 0;
}
void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f) {}
int usb_xfer_setup(struct usb_dev *d, struct usb_iface *f, const u8 *ep, u32 n,
                   struct usb_xfer *x)
{
    stream = x;
    x->open = 1;
    return 0;
}
int usb_xfer_start(struct usb_xfer *x) { ++starts; return 0; }
void usb_xfer_unsetup_begin(struct usb_xfer *x) { x->open = 0; }

static int send(u8 *data, int size)
{
    int before = reports, active = starts;
    stream->actual = size;
    stream->buf.va = data;
    stream->error = USB_X_OK;
    stream->done(stream);
    return starts == active + 1 && reports == before + 1;
}

static int exercise(u8 app, u8 *desc, int length, int rev)
{
    static const struct usb_hc_ops ops = { .buf_alloc = alloc_buf, .buf_free = free_buf };
    static struct usb_hc hc = { .ops = &ops };
    u8 cfg[] = {9,4,0,0,1,3,0,0,0, 9,0x21,0x11,1,0,1,0x22,length,0,
                7,5,0x81,3,8,0,1};
    struct usb_dev d = { .hc = &hc, .cfg = cfg, .cfg_len = sizeof(cfg),
                         .ddesc = { [8] = 0x34,0x12,0x78,0x56,rev,1 } };
    struct usb_iface f = { .app = app };
    const struct usb_class *c = 0;
    if (hidpad_module_init(&c) || c != &hid_pad_class) return 23;
    if (!c->match(&d, &f) || c->attach(&d, &f) != -USB_E_BUSY || !req.buf) return 1;
    kmemcpy(req.buf->va, desc, length);
    req.actual = length;
    req.done(&req);
    if (c->attach(&d, &f) || live != 3 || error) return 2;
    if (caps.vid != 0x1234 || caps.pid != 0x5678 || caps.size != sizeof(caps)) return 3;
    if (app == 4) {
        u8 press[] = {3,1}, right[] = {9,2,127}, release[] = {3,0};
        if (!send(press, 2) || state.buttons != 0x1000 || state.lx) return 4;
        if (!send(right, 3) || state.buttons != 0x1008 || state.lx != 32767) return 21;
        if (!send(release, 2) || state.buttons != 8 || state.lx != 32767) return 22;
    } else {
        u8 data[] = {0x80,127,127,0x80,0x11,4};
        if (!send(data, 6)) return 5;
        if (rev == 2) {
            if (caps.map_src != 1 || caps.caps.buttons != 0x2000 ||
                caps.caps.lx || state.buttons != 0x2000 || state.lx) return 6;
        } else {
            if (caps.map_src != 2 || caps.caps.buttons != 0xf3ff ||
                caps.caps.lt != 255 || caps.caps.rx != 32767) return 7;
            if (state.buttons != 0x1009 || state.lt != 255 || state.rt ||
                state.lx != -32768 || state.ly != -32767 ||
                state.rx != 32767 || state.ry != 32767) return 8;
            data[4] = 8;
            if (!send(data, 6) || state.buttons) return 20;
        }
    }
    c->gone(&d, &f);
    if (live != 1) return 9;
    c->detach(&d, &f);
    c->release(&d, &f);
    return live || error || f.sc ? 10 : 0;
}

int probe(void)
{
    int rc = exercise(5, gamepad, sizeof(gamepad), 3);
    if (!rc) rc = exercise(5, gamepad, sizeof(gamepad), 2);
    if (!rc) rc = exercise(4, joystick, sizeof(joystick), 3);
    return rc;
}
