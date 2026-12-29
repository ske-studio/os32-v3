/* Wired Xbox One (045e:02d1). Microsoft [MS-GIPUSB] 3.1.5.4,
 * 3.1.5.5.5-7, 3.1.5.6.1 and 3.1.5.6.1.1.
 * esp-cpp/espp 949952d20649cd5f0b6ee338153e7929004e5760 (MIT),
 * components/xbox_host/include/gip.hpp:48-59,69-126,138-196 and
 * components/xbox_host/src/xbox_host.cpp:73-81,417-427,578-590,606-614.
 */
#include "types.h"
#include "kstring.h"
#include "os32_in2.h"
#include "os32_kapi_shared.h"
#include "sys/dev/usb/usb_core.h"
#include "sys/hal/input/in2_int.h"

static int xgip_power(u8 *out, u8 seq)
{
    const u8 msg[] = {0x05, 0x20, seq, 0x01, 0x00};
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

static inline int xgip_led(u8 *out, u8 seq)
{
    const u8 msg[] = {0x0a, 0x20, seq, 0x03, 0x00, 0x01, 0x14};
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

/* Saved four-byte header of a complete primary-device message. */
static inline int xgip_ack(u8 *out, const u8 *header)
{
    const u8 msg[13] = {0x01, 0x20, header[2], 0x09, 0x00,
                        header[0], header[1] & 0xef, header[3]};
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

static inline int xgip_vibration(u8 *out, u8 seq, u16 left, u16 right)
{
    int active = left || right;
    const u8 msg[] = {
        0x09, 0x00, seq, 0x09, 0x00, 0x0f, 0x00, 0x00,
        (left * 100u + 32767) / 65535, (right * 100u + 32767) / 65535,
        active ? 0xff : 0x00, 0x00, active ? 0xeb : 0x00
    };
    kmemcpy(out, msg, sizeof(msg));
    return sizeof(msg);
}

static u16 xgip_le16(const u8 *p)
{
    return p[0] | (p[1] << 8);
}

/* Decode the first message only. The transfer cursor belongs to the caller. */
static inline int xgip_input(const u8 *p, unsigned remaining, IN2_Gamepad *g)
{
    static const u16 buttons[] = {
        0, 0, IN2_BTN_START, IN2_BTN_BACK,
        IN2_BTN_A, IN2_BTN_B, IN2_BTN_X, IN2_BTN_Y,
        IN2_BTN_DPAD_UP, IN2_BTN_DPAD_DOWN, IN2_BTN_DPAD_LEFT, IN2_BTN_DPAD_RIGHT,
        IN2_BTN_LSHOULDER, IN2_BTN_RSHOULDER, IN2_BTN_LTHUMB, IN2_BTN_RTHUMB
    };
    if (remaining < 4 || p[0] != 0x20 || (p[1] & 0xef) ||
        (p[3] != 0x0e && p[3] != 0x20) || remaining < 4u + p[3])
        return 0;

    u16 bits = xgip_le16(p + 4);
    u16 pressed = 0;
    for (int i = 2; i < 16; ++i)
        if (bits & (1u << i))
            pressed |= buttons[i];

    *g = (IN2_Gamepad){
        .buttons = pressed,
        .lt = (xgip_le16(p + 6) * 255u + 511) / 1023,
        .rt = (xgip_le16(p + 8) * 255u + 511) / 1023,
        .lx = (i16)xgip_le16(p + 10), .ly = (i16)xgip_le16(p + 12),
        .rx = (i16)xgip_le16(p + 14), .ry = (i16)xgip_le16(p + 16)
    };
    return 1;
}


struct xgip_pad {
    struct usb_xfer in, out;
    int slot;
    u8 cursor, header[4], led, ack, power;
    u16 generation, left, right;
    u8 dev, seq, vib_seq, pending, sending, stopped, in_setup, out_setup;
};

static int xgip_endpoints(struct usb_dev *d, struct usb_iface *f,
                          const u8 **in, const u8 **out)
{
    if (d->speed != USB_SPEED_FULL || f->class_code != 0xff) return 0;
    int xusb = f->subclass == 0x5d && f->protocol == 1 && !f->alt;
    if (!xusb && (xgip_le16(d->ddesc + 8) != 0x045e ||
        xgip_le16(d->ddesc + 10) != 0x02d1 ||
        f->subclass != 0x47 || f->protocol != 0xd0)) return 0;
    int selected = 0;
    for (u32 off = 0; off + 2 <= d->cfg_len; ) {
        const u8 *p = d->cfg + off;
        if (p[0] < 2 || off + p[0] > d->cfg_len) return 0;
        if (p[1] == USB_DESC_INTERFACE) {
            selected = p[0] >= 9 && p[2] == f->num && p[3] == f->alt &&
                       p[5] == 0xff && p[6] == f->subclass && p[7] == f->protocol;
            *in = *out = 0;
        } else if (selected && p[1] == USB_DESC_ENDPOINT && p[0] >= 7 &&
                   (p[3] & 3) == USB_EP_INTERRUPT) {
            if (xusb) {
                u16 mps = xgip_le16(p + 4);
                if ((p[2] & USB_DIR_IN) && (p[2] & USB_EP_NUM_MASK) && p[6] &&
                    mps >= 20 && mps <= 64) {
                    *in = p;
                    return 1;
                }
            } else if (xgip_le16(p + 4) == 64) {
                if (p[2] & USB_DIR_IN) *in = p;
                else *out = p;
                if (*in && *out) return 1;
            }
        }
        off += p[0];
    }
    return 0;
}

static int xgip_match(struct usb_dev *d, struct usb_iface *f)
{
    const u8 *in, *out;
    return xgip_endpoints(d, f, &in, &out);
}

static void xgip_rumble(void *ctx, u16 left, u16 right)
{
    struct xgip_pad *p = ctx;
    if (p->stopped) return;
    p->left = left;
    p->right = right;
    p->pending = 1;
}

static void xgip_gone(struct usb_dev *d, struct usb_iface *f)
{
    struct xgip_pad *p = f->sc;
    (void)d;
    if (!p || p->stopped) return;
    p->stopped = 1;
    p->pending = p->led = p->ack = p->power = 0;
    if (p->slot >= 0) in2_pad_detach(p->slot);
    if (p->dev) input_src_release(p->dev, p->generation);
    p->slot = -1;
    p->dev = 0;
}

static void xgip_detach(struct usb_dev *d, struct usb_iface *f)
{
    struct xgip_pad *p = f->sc;
    xgip_gone(d, f);
    if (!p) return;
    usb_ctrl_cancel_owner(d, f);
    if (p->in_setup) usb_xfer_unsetup_begin(&p->in);
    if (p->out_setup) usb_xfer_unsetup_begin(&p->out);
    p->in_setup = p->out_setup = 0;
}

static void xgip_release(struct usb_dev *d, struct usb_iface *f)
{
    (void)d;
    if (f->sc) usbp_mem_free(f->sc);
    f->sc = 0;
}

/* Keep the IN buffer until every reply for this message has started. */
static void xgip_scan(struct xgip_pad *p)
{
    struct usb_xfer *in = &p->in;
    if (!p->out_setup) {
        /* SDL hidapi/SDL_hidapi_xbox360.c, XINPUT_GAMEPAD (little endian). */
        const u8 *b = in->buf.va;
        if (in->actual == 20 && b[0] == 0 && b[1] == 0x14) {
            IN2_Gamepad g = {
                xgip_le16(b + 2) & 0xf3ff, b[4], b[5],
                (i16)xgip_le16(b + 6), (i16)xgip_le16(b + 8),
                (i16)xgip_le16(b + 10), (i16)xgip_le16(b + 12)
            };
            in2_pad_report_native(p->slot, &g);
        }
    } else while (in->actual - p->cursor >= 4) {
        const u8 *h = (const u8 *)in->buf.va + p->cursor;
        unsigned remaining = in->actual - p->cursor;
        if ((h[1] & 0xc0) || (h[3] & 0x80) || h[3] > remaining - 4) break;
        p->cursor += 4 + h[3];
        IN2_Gamepad g;
        if (xgip_input(h, remaining, &g))
            in2_pad_report_native(p->slot, &g);
        if (h[0] == 0x02 && (h[1] & 0xef) == 0x20 && h[3] == 0x1c)
            p->power = 1;
        if (h[1] == 0x10 || h[1] == 0x30) {
            kmemcpy(p->header, h, sizeof(p->header));
            p->ack = 1;
        }
        if (p->ack || p->power) return;
    }
    (void)usb_xfer_start(in);
}

static void xgip_halt_done(struct usb_ctrl_req *r);
static void xgip_in_recover(struct xgip_pad *p)
{
    if (usb_clear_halt(&p->in, xgip_halt_done, p) < 0)
        (void)usb_xfer_start(&p->in);
}
static void xgip_halt_done(struct usb_ctrl_req *r)
{
    struct xgip_pad *p = r->ctx;
    if (p->stopped || r->error == USB_X_CANCELLED) return;
    if (!r->error || r->error == USB_X_STALL) (void)usb_xfer_start(&p->in);
    else xgip_in_recover(p);
}

static void xgip_done(struct usb_xfer *x)
{
    struct xgip_pad *p = x->ctx;
    if (p->stopped) return;
    if (x == &p->out) p->sending = 0;
    else if (x->error == USB_X_OK || x->error == USB_X_SHORT) {
        p->cursor = 0;
        xgip_scan(p);
    } else if (x->error != USB_X_CANCELLED) xgip_in_recover(p);
}

static void xgip_tick(struct usb_dev *d, struct usb_iface *f, u32 now_ms)
{
    struct xgip_pad *p = f->sc;
    (void)d;
    (void)now_ms;
    if (!p->out_setup || p->stopped || p->sending) return;
    struct usb_xfer *out = &p->out;
    u8 *seq = &p->seq;
    u8 *request;
    if (p->led) {
        request = &p->led;
        out->len = xgip_led(out->buf.va, *seq);
    } else if (p->ack) {
        request = &p->ack;
        seq = 0;
        out->len = xgip_ack(out->buf.va, p->header);
    } else if (p->power) {
        request = &p->power;
        out->len = xgip_power(out->buf.va, *seq);
    } else if (p->pending) {
        request = &p->pending;
        seq = &p->vib_seq;
        out->len = xgip_vibration(out->buf.va, *seq, p->left, p->right);
    } else return;

    if (usb_xfer_start(out) < 0) return;
    p->sending = 1;
    *request = 0;
    if (seq && ++(*seq) == 0) *seq = 1;
    if ((request == &p->ack || request == &p->power) && !p->power)
        xgip_scan(p);
}

static int xgip_attach(struct usb_dev *d, struct usb_iface *f)
{
    const u8 *in, *out;
    if (!xgip_endpoints(d, f, &in, &out)) return -USB_E_INVAL;
    struct xgip_pad *p = usbp_mem_alloc(sizeof(*p));
    if (!p) return -USB_E_NOMEM;
    f->sc = p;
    *p = (struct xgip_pad){ .slot = -1, .led = 1, .seq = 1, .vib_seq = 1 };
    u16 size = xgip_le16(in + 4);
    int rc = usb_xfer_setup(d, f, in, size, &p->in);
    if (rc < 0) goto fail;
    p->in_setup = 1;
    if (out) {
        rc = usb_xfer_setup(d, f, out, 13, &p->out);
        if (rc < 0) goto fail;
        p->out_setup = 1;
    }
    p->in.done = p->out.done = xgip_done;
    p->in.ctx = p->out.ctx = p;

    IN2_PadCaps caps = {
        .size = sizeof(caps), .name = "Xbox GIP",
        .vid = xgip_le16(d->ddesc + 8), .pid = xgip_le16(d->ddesc + 10),
        .caps = {0xf3ff, 255, 255, 32767, 32767, 32767, 32767},
    };
    if (out) caps.vib = (IN2_Vibration){65535, 65535};
    else kmemcpy(caps.name, "Xbox XUSB", sizeof("Xbox XUSB"));
    int dev = input_src_register(INPUT_KIND_PAD, INPUT_ORIGIN_USB, &p->generation);
    if (dev <= 0) { rc = -USB_E_NOMEM; goto fail; }
    p->dev = dev;
    p->slot = in2_pad_attach(dev, &caps, out ? xgip_rumble : 0, p);
    if (p->slot < 0) {
        rc = p->slot == OS32_ERR_INVAL ? -USB_E_INVAL : -USB_E_NOMEM;
        goto fail;
    }
    p->in.len = size;
    p->in.short_ok = 1;
    rc = usb_xfer_start(&p->in);
    if (rc < 0) goto fail;
    if (!out) return 0;
    p->out.len = xgip_power(p->out.buf.va, p->seq);
    rc = usb_xfer_start(&p->out);
    if (rc < 0) goto fail;
    p->sending = 1;
    ++p->seq;
    return 0;
fail:
    xgip_detach(d, f);
    return rc == -USB_E_BUSY ? -USB_E_INVAL : rc;
}

const struct usb_class xgip_pad_class = {
    .match = xgip_match, .attach = xgip_attach, .detach = xgip_detach,
    .tick = xgip_tick, .gone = xgip_gone, .release = xgip_release,
    .log = "[usb] pad %u:%u.%u addr=%u iface=%u rc=%d",
};
