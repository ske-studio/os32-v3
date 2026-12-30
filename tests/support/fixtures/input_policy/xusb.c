/* F310 X: device replies, one interrupt TD and a simulated frame clock. */
#include "os32_kapi_shared.h"
#include "av_contract.h"
#include "sys/dev/usb/usb_walk.h"
#include "sys/dev/usb/ohci_internal.h"
#include "sys/hal/input/in2_int.h"

static u8 config[] = {
    9,2,48,0,2,1,0,0x80,50,
    9,4,0,0,2,0xff,0x5d,1,0, 7,5,0x81,3,32,0,4, 7,5,2,3,32,0,4,
    9,4,1,0,1,0xff,0x5e,3,0, 7,5,0x83,3,32,0,4
};
static int bad, failure, sources, starts, blocks, controls, events;
static int used[4];
static u32 pool[4][256];
static u8 dma[USB_CFG_MAX];
static struct usb_hc hc;
static struct ohci_td_hw hw;
static struct ohci_ed_hw head;
static struct ohci_ed ed;
static struct ohci_td td = {.hw = &hw, .stage = TD_DATA, .len = 32};
static struct ohci_xp xp;
static u16 frame_no;
unsigned input_test_irq;
int res_owner_get(void) { return 1; }
int av_focus_owner(void) { return 1; }
u32 in2_time_ms(void) { return 42; }
int in2_ring_push(const InputEvent *e)
{
    bad |= e->src != 7 || e->type != INPUT_EVENT_PADBTN;
    ++events;
    return 0;
}
int input_src_register(u8 kind, u8 origin, u16 *gen)
{
    if (failure == 2) return OS32_ERR_FULL;
    *gen = 9;
    bad |= sources++ != 0 || kind != INPUT_KIND_PAD || origin != INPUT_ORIGIN_USB;
    return 7;
}
void input_src_release(u8 dev, u16 gen)
{
    IN2_PadState s;
    bad |= dev != 7 || gen != 9 || --sources != 0;
    if (failure != 3) bad |= in2_pad_state(0, &s) != OS32_ERR_NOTFOUND;
}

void *usbp_mem_alloc(u32 size)
{
    if (failure == 1 && controls == 5) return 0;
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
    *b = (struct usb_dma){.size = n, .va = dma};
    return 0;
}
static void buf_free(struct usb_hc *h, struct usb_dma *b) {}
void usbp_dma_sync(struct usb_dma *b, u32 off, u32 len, int dir) {}
void usbp_log(const char *fmt, ...) {}
u32 usbp_ms(void) { return frame_no; }
void usb_hc_dead(struct usb_hc *h, u32 why) { __builtin_trap(); }
void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f) {}
int usb_ctrl_owner_drained(struct usb_dev *d, struct usb_iface *f) { return 1; }
int usb_port_op(struct usb_walk *w, u8 op) { w->status = 1; return 1; }
int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    static const u8 device[18] = {18,1,0,2,0,0,0,8,0x6d,4,0x1d,0xc2};
    int n = le16_rd(s->length);
    struct usb_ctrl_req r = {.ctx = ctx, .actual = n};
    ++controls;
    if (s->request == USB_REQ_GET_DESCRIPTOR)
        kmemcpy(b->va, s->value[1] == USB_DESC_DEVICE ? device : config, n);
    else bad |= s->request != USB_REQ_SET_CONFIGURATION || s->value[0] != 1;
    done(&r);
    return 0;
}

static u16 frame(struct usb_hc *h) { return frame_no; }
static int alloc(struct usb_hc *h, struct usb_xfer *x) { return 0; }
static void release(struct usb_hc *h, struct usb_xfer *x) {}
static int enter(struct usb_hc *h, struct usb_xfer *x)
{
    bad |= x->pipe.ep != 0x81 || x->pipe.interval != 4 || x->len != 32 || !x->short_ok;
    ++starts;
    xp = (struct ohci_xp){.ed = &head, .pipe = &x->pipe, .cur = &td, .last = &td};
    xp.sets[x->curr_set].ed = &ed;
    x->hcpriv = &xp;
    return failure == 4 ? -USB_E_BUSY : 0;
}
void ohci_xfer_close_done(struct usb_hc *h, struct usb_xfer *x)
{
    bad |= x->error != USB_X_SHORT;
    usb_xfer_notify(x);
}
static int report(int n, int buttons, int packet)
{
    IN2_PadState s;
    int before = starts;
    dma_le32_put(&hw.be, 100 + td.len - 1);
    dma_le32_put(&hw.cbp, 100 + n);
    ohci_scan(&hc, 1);
    usb_xfer_callbacks(&hc);
    return starts == before + 1 && hc.active && !in2_pad_state(0, &s) &&
           s.packet == packet && s.pad.buttons == buttons;
}
static void service(void)
{
    frame_no += 2;
    usb_xfer_service(&hc);
    usb_xfer_callbacks(&hc);
}

static int cancelled;
static void close_in(struct usb_hc *h, struct usb_xfer *x)
{
    bad |= x != h->active || x->error != USB_X_CANCELLED;
    ++cancelled;
}
struct usb_dev **usb_port_child(struct usb_hc *h, struct usb_dev *parent, u8 port)
{
    return h->root_child;
}
int usb_hub_children_done(struct usb_dev *d) { return 1; }
void usb_dev_return(struct usb_dev *d) { bad |= hc.root_child[0] || hc.devices[1]; }

static int enumerate(void)
{
    static const struct usb_hc_ops ops = {
        .buf_alloc = buf_alloc, .buf_free = buf_free,
        .frame = frame, .xfer_alloc = alloc,
        .xfer_free = release, .xfer_enter = enter, .xfer_close = close_in};
    struct usb_dev d = {.hc = &hc, .speed = USB_SPEED_FULL, .addr = 1};
    struct usb_walk w = {.hc = &hc, .scratch.va = dma};
    struct usb_iface *f = d.ifs;
    IN2_PadCaps c = {0};
    IN2_PadState s;
    hc = (struct usb_hc){.ops = &ops, .state = HC_RUNNING,
                         .explore = {.step = EX_A2, .child = &d}};
    controls = starts = events = 0;
    if (failure == 3)
        for (int i = 0; i < 4; ++i)
            if (in2_pad_attach(i + 1, &c, 0, 0) != i) return 1;
    for (int i = 0; !usb_enum_step(&w); ++i) {
        if (i > 80) return 2;
        service();
    }
    if (controls != 5 || f[1].attached || bad) return 3;
    if (failure) {
        if (f->attached || f->sc || hc.active || sources || starts != (failure == 4)) return 4;
        if (failure == 3)
            for (int i = 0; i < 4; ++i) in2_pad_detach(i);
    } else {
        if (!f->attached || starts != 1 || in2_pad_caps(0, &c) ||
            c.vid != 0x046d || c.pid != 0xc21d || memcmp(c.name, "Xbox XUSB", 10) ||
            c.vib.left || c.vib.right || c.caps.buttons != 0xf3ff) return 5;
        IN2_Vibration v = {1, 1};
        if (in2_pad_vibrate(0, &v)) return 6;
        f->cls->tick(&d, f, 1);
        const i16 axes[][4] = {
            {-32768, 32767, 1234, -5678}, {32767, -32768, -5678, 1234},
            {1234, -5678, -32768, 32767}, {-5678, 1234, 32767, -32768}
        };
        const u8 sample[20] = {0,20,255,255,1,255};
        kmemcpy(dma, sample, 20);
        int packet = 0;
        for (int i = 0; i < 4; ++i) {
            const i16 *a = axes[i];
            for (int j = 0; j < 4; ++j) {
                dma[6 + 2*j] = a[j];
                dma[7 + 2*j] = (u16)a[j] >> 8;
            }
            ++packet;
            if (!report(20, 0xf3ff, packet) || !report(20, 0xf3ff, packet) || events != 1 ||
                in2_pad_state(0, &s) || s.pad.lt != 1 || s.pad.rt != 255 ||
                s.pad.lx != a[0] || s.pad.ly != a[1] ||
                s.pad.rx != a[2] || s.pad.ry != a[3]) return 7;
        }
        dma[2] = dma[3] = 0;
        if (!report(19, 0xf3ff, packet) || !report(21, 0xf3ff, packet)) return 8;
        dma[0] = 1;
        if (!report(20, 0xf3ff, packet)) return 9;
        dma[0] = 0;
        dma[1] = 19;
        if (!report(20, 0xf3ff, packet)) return 10;
        dma[1] = 20;
        int previous = 0xf3ff;
        for (int i = 0; i < 16; ++i) {
            int bit = 1 << i, expected = bit & 0xf3ff;
            dma[2] = bit;
            dma[3] = bit >> 8;
            packet += previous != expected;
            if (!report(20, expected, packet)) return 11;
            previous = expected;
        }
        int before = starts, pressed = events;
        cancelled = 0;
        hc.root_child[0] = hc.devices[1] = &d;
        d.ctrl.dev = &d;
        usb_free_device_begin(&d);
        for (int i = 0; !usb_free_device_step(&d); ++i) {
            if (i > 80) return 13;
            service();
        }
        if (hc.active || starts != before || cancelled != 1 ||
            events != pressed + 1 || sources) return 12;
        if (in2_pad_attach(1, &c, 0, 0) != 0) return 15;
        in2_pad_detach(0);
    }
    if (d.cfg) usbp_mem_free(d.cfg);
    return bad || blocks || sources || !in2_pad_state(0, &s) ? 14 : 0;
}

int probe(void)
{
    usb_class_register(&xgip_pad_class);
    usb_class_register(&hid_kbd_class);
    usb_class_register(&hid_mouse_class);
    for (failure = 5; failure >= 0; --failure) {
        config[16] = failure == 5 ? 2 : 1;
        int rc = enumerate();
        if (rc) return 20 * failure + rc;
    }
    failure = 0;
    config[4] = config[13] = 1;
    config[2] = 25; /* IN only */
    return enumerate();
}

static int ignore(struct usb_dev *d, struct usb_iface *f) { return 0; }
const struct usb_class hid_kbd_class = {.match = ignore};
const struct usb_class hid_mouse_class = {.match = ignore};
const struct usb_class usb_hub_class = {.match = ignore};
