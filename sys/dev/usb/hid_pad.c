#include "sys/dev/usb/hid_boot.h"
#include "sys/hal/input/in2_int.h"
#include "os32_kapi_shared.h"
#include "pad2_map.h"

struct hid_pad {
    struct hid_boot boot;                      /* 先頭。f->sc が指す。返すのは hid_release だけ */
    int slot; u16 generation; u8 dev;          /* slot -1 = 未取得、dev 0 = 未登録 */
    u8 nbtn, naxis, nhat, axis_seen;
    u8 what[512];                              /* usage[] の添字 → 0 = 捨てる、0x20+N = ボタン N、0x40+16×H = hat H、0x60+N = 軸 N */
    i32 amin[8]; u32 aspan[8]; u8 ashift[8];   /* 軸 N の min、寄せた後の span (1〜65535)、寄せた桁 */
    i32 hmin[2]; u8 hfour[2];                  /* hat H の min、4 方向なら 1 */
    u32 btn[HID_IDS]; u8 hat[HID_IDS][2]; i16 axis[8];   /* ボタンと hat は ID 別の最新 (合成は OR)、軸は最後の値 */
    Pad2Map map;                               /* 表の行か既定。attach の後は変えない */
};

static void pad_number(struct hid_pad *p, u32 axes[8])
{
    struct hid_report *r = &p->boot.report;
    for (int i = 0; i < r->fields; ++i) {
        struct hid_field *f = &r->field[i];
        int variable = f->flags & HID_VARIABLE;
        int count = variable && f->count < f->usages ? f->count : f->usages;
        for (int j = f->first; j < f->first + count; ++j) {
            u32 u = r->usage[j], span = f->max - (u32)f->min;
            if ((u >> 16) == 9 && p->nbtn < 32) {
                p->what[j] = 0x20 + p->nbtn++;
            } else if (variable && u == 0x10039 && p->nhat < 2 &&
                       (span == 7 || span == 3)) {
                int h = p->nhat++;
                f->flags |= 64; /* Null state: neutral emits no direction. */
                p->what[j] = 0x40 + 16 * h;
                p->hmin[h] = f->min;
                p->hfour[h] = span == 3;
            } else if (variable && !(f->flags & HID_RELATIVE) && span && p->naxis < 8 &&
                       ((u >= 0x10030 && u <= 0x10037) || (u >= 0x200ba && u <= 0x200c5))) {
                int n = p->naxis++;
                axes[n] = u;
                p->what[j] = 0x60 + n;
                p->amin[n] = f->min;
                while (span > 65535) {
                    span >>= 1;
                    ++p->ashift[n];
                }
                p->aspan[n] = span;
            }
        }
    }
}

static u8 first_axis(const u32 axes[8], u32 usage)
{
    for (int i = 0; i < 8; ++i)
        if (axes[i] == usage) return 0x60 + i;
    return 0;
}

static void pad_default(struct hid_pad *p, const u32 axes[8])
{
    static const u8 buttons[] = {
        0x41,0x44,0x48,0x42, 0x29,0x28,0x2a,0x2b,
        0x24,0x25,0,0, 0x20,0x21,0x22,0x23
    };
    for (int i = 0; i < 16; ++i)
        if (i < 4 ? p->nhat : buttons[i] < 0x20 + p->nbtn)
            p->map.btn_src[i] = buttons[i];

    u8 *a = p->map.axis_src;
    u8 z = first_axis(axes, 0x10032), rz = first_axis(axes, 0x10035);
    u8 rx = first_axis(axes, 0x10033), ry = first_axis(axes, 0x10034);
    u8 brake = first_axis(axes, 0x200c5), accel = first_axis(axes, 0x200c4);
    a[0] = first_axis(axes, 0x10030);
    a[1] = first_axis(axes, 0x10031);
    if (z && rz) {
        a[2] = z;
        a[3] = rz;
    } else if (rx && ry) {
        a[2] = rx;
        a[3] = ry;
    }
    if (z && rz && rx && ry) {
        a[4] = rx;
        a[5] = ry;
    } else if (brake && accel) {
        a[4] = brake;
        a[5] = accel;
    } else {
        if (p->nbtn > 6) a[4] = 0x26;
        if (p->nbtn > 7) a[5] = 0x27;
    }
}

static int pad_open(struct hid_pad *p)
{
    u32 axes[8] = {0};
    pad_number(p, axes);
    if (!p->nbtn && !p->nhat && !p->naxis) return -USB_E_INVAL;
    const u8 *d = p->boot.dev->ddesc;
    IN2_PadCaps caps = {
        .size = sizeof(caps), .name = "HID pad",
        .vid = le16_rd(d + 8), .pid = le16_rd(d + 10), .map_src = 1
    };
    if (!pad2_map_lookup(caps.vid, caps.pid, le16_rd(d + 12), &p->map)) {
        pad_default(p, axes);
        caps.map_src = 2;
    }
    for (int i = 0; i < 16; ++i)
        if (p->map.btn_src[i]) caps.caps.buttons |= 1u << i;
    const u8 *a = p->map.axis_src;
    if (a[0]) caps.caps.lx = 32767;
    if (a[1]) caps.caps.ly = 32767;
    if (a[2]) caps.caps.rx = 32767;
    if (a[3]) caps.caps.ry = 32767;
    if (a[4]) caps.caps.lt = 255;
    if (a[5]) caps.caps.rt = 255;

    int dev = input_src_register(INPUT_KIND_PAD, INPUT_ORIGIN_USB, &p->generation);
    if (dev <= 0) return -USB_E_NOMEM;
    p->dev = dev;
    p->slot = in2_pad_attach(p->dev, &caps, 0, p);
    if (p->slot < 0)
        return p->slot == OS32_ERR_INVAL ? -USB_E_INVAL : -USB_E_NOMEM;
    return 0;
}

struct pad_sample {
    struct hid_pad *p;
    u32 btn;
    i16 axis[8];
    u8 hat[2], seen;
};

static int pad_emit(void *out, u32 usage, long long value, u32 flags)
{
    static const u8 directions[] = {1,3,2,6,4,12,8,9};
    struct pad_sample *s = out;
    struct hid_pad *p = s->p;
    u8 w = p->what[(flags >> 16) & 511];
    (void)usage;
    if (w >= 0x60) {
        int n = w - 0x60;
        u32 v = (u32)(value - p->amin[n]) >> p->ashift[n];
        s->axis[n] = (i16)(v * 65535u / p->aspan[n] - 32768);
        s->seen |= 1u << n;
    } else if (w >= 0x40) {
        int h = (w - 0x40) >> 4;
        int d = value - p->hmin[h];
        s->hat[h] = p->hfour[h] ? 1 << d : directions[d];
    } else if (w && value) {
        s->btn |= 1u << (w - 0x20);
    }
    return 1;
}

static void pad_done(struct usb_xfer *x)
{
    struct hid_pad *p = x->ctx;
    if (p->boot.stopped || (x->error != USB_X_OK && x->error != USB_X_SHORT)) return;
    struct pad_sample s = { .p = p };
    int id = hid_read(&p->boot.report, x->buf.va, x->actual, pad_emit, &s);
    if (id >= 0) {
        Pad2Raw raw = { .nbtn = p->nbtn, .naxis = p->naxis, .nhat = p->nhat };
        IN2_Gamepad g;
        p->btn[id] = s.btn;
        kmemcpy(p->hat[id], s.hat, sizeof(s.hat));
        for (int n = 0; n < p->naxis; ++n)
            if (s.seen & (1u << n)) p->axis[n] = s.axis[n];
        p->axis_seen |= s.seen;
        kmemcpy(raw.axis, p->axis, sizeof(raw.axis));
        for (int i = 0; i < p->boot.report.ids; ++i) {
            raw.btn |= p->btn[i];
            raw.hat[0] |= p->hat[i][0];
            raw.hat[1] |= p->hat[i][1];
        }
        if (!pad2_map_apply(&p->map, &raw, p->axis_seen, &g))
            in2_pad_report_native(p->slot, &g);
    }
    (void)usb_xfer_start(x);
}

static int pad_match(struct usb_dev *d, struct usb_iface *f)
{
    return hid_match(d, f, 0, 5) || hid_match(d, f, 0, 4);
}

static void hid_input_release(struct hid_boot *b)             /* hid_gone から 1 回。取得の逆の順 */
{
    struct hid_pad *p = (struct hid_pad *)b;
    if (p->slot >= 0) in2_pad_detach(p->slot);
    if (p->dev) input_src_release(p->dev, p->generation);
    p->slot = -1;
    p->dev = 0;
}

static int pad_attach(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_pad *p = f->sc;
    if (!p) {
        p = usbp_mem_alloc(sizeof(*p));
        if (!p) return -USB_E_NOMEM;
        kmemset(p, 0, sizeof(*p));
        p->slot = -1;
        f->sc = p;
        p->boot.dev = d;
        p->boot.iface = f;
        p->boot.app = f->app;
    }
    if (!p->boot.stopped && p->boot.stage == OPEN_IN && p->slot < 0) {
        int rc = pad_open(p);
        if (rc < 0) {
            hid_stop(&p->boot);
            return rc;
        }
    }
    return hid_progress(&p->boot, 0, pad_done);
}

const struct usb_class hid_pad_class = {
    .log = "[usb] hidpad %u:%u.%u addr=%u iface=%u rc=%d",
    .match = pad_match, .attach = pad_attach, .detach = hid_detach,
    .gone = hid_gone, .tick = 0, .release = hid_release
};
