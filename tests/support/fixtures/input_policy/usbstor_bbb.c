#include "sys/dev/usb/umass_bbb.h"
#include "sys/dev/usb/usb_walk.h"
#include "../fail.h"
#include <stdarg.h>

static struct bbb b;
static struct usb_xfer *pending;
static struct usb_ctrl_req ctrl;
static int logged, count, reject, allocated, key, asc, attempts;
static u8 slots[2][64], data[512];
static struct usb_dma buf = { .va = data, .size = sizeof(data) };
const struct usb_class *usb_class_table[USB_CLASS_MAX];

u32 usbp_irq_save(void) { return 0; }
void usbp_irq_restore(u32 flags) {}
u32 usbp_ms(void) { return 100; }
void *usbp_mem_alloc(u32 bytes) { return 0; }
void usbp_mem_free(void *p) {}
int usb_port_op(struct usb_walk *w, u8 op) { return 0; }
int usb_class_unsetup_done(struct usb_dev *d, struct usb_iface *f) { return 1; }
void usbp_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (!kstrcmp(fmt, "[usb] addr=%u iface=%u unsupported class=%02x subclass=%02x protocol=%02x"))
        logged = va_arg(ap, int) == 1 && va_arg(ap, int) == 4 && va_arg(ap, int) == 8 &&
                 va_arg(ap, int) == 6 && va_arg(ap, int) == 0;
    va_end(ap);
}

static int alloc(struct usb_hc *hc, u32 n, u32 align, struct usb_dma *d)
{
    if (allocated >= 2 || n != 64) return -USB_E_NOMEM;
    d->va = slots[allocated++];
    d->size = n;
    return 0;
}
static void release(struct usb_hc *hc, struct usb_dma *d) { allocated--; }
int usb_xfer_setup_ext(struct usb_dev *d, struct usb_iface *f, const u8 *ep,
                       u32 max, struct usb_xfer *x)
{
    x->open = 1;
    x->pipe.ep = ep[2];
    x->dev = d;
    x->owner = f;
    return 0;
}
void usb_xfer_unsetup_begin(struct usb_xfer *x) { x->open = 0; }
void usb_ctrl_cancel_owner(struct usb_dev *d, struct usb_iface *f) {}
int usb_xfer_start(struct usb_xfer *x)
{
    if (++count == reject) return -USB_E_NOMEM;
    pending = x;
    return 0;
}
int usb_ctrl_async(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                   struct usb_dma *dma, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    if (++count == reject) return -USB_E_NOMEM;
    ctrl = (struct usb_ctrl_req){ .setup = *s, .done = done, .ctx = ctx };
    return 0;
}
static void complete(int error, int actual)
{
    struct usb_xfer *x = pending;
    FAIL_IF(!x, "missing_bulk");
    pending = 0;
    x->actual = actual;
    x->error = error;
    x->done(x);
}
static void control(u8 req, u8 index)
{
    FAIL_IF(!ctrl.done || ctrl.setup.request != req || ctrl.setup.index[0] != index ||
            ctrl.setup.type != (req == 255 ? 0x21 : 2), "control_order");
    struct usb_ctrl_req r = ctrl;
    ctrl.done = 0;
    r.done(&r);
}
static void status(u32 sig, u32 tag, u8 code)
{
    FAIL_IF(pending != &b.in || pending->len != 13 || pending->short_ok, "csw_layout");
    u8 *p = pending->buf.va;
    le32_wr(p, sig);
    le32_wr(p + 4, tag);
    p[12] = code;
    complete(0, 13);
}
static void reset(void)
{
    control(255, 4);
    control(1, 0x81);
    control(1, 2);
    FAIL_IF(!bbb_idle(&b) || b.result != BBB_ERROR, "reset_complete");
}
void usb_wait(int (*done)(void *), void *ctx)
{
    u8 *p = pending->buf.va;
    int sense = p[15] == 3;
    FAIL_IF(p[15] != 0 && !sense, "sense_opcode");
    complete(0, 31);
    if (sense) {
        FAIL_IF(!pending || pending->len != 18, "sense_length");
        p = pending->buf.va;
        kmemset(p, 0, 18);
        p[0] = 0x70;
        p[2] = key;
        p[12] = asc == 0x129 ? (attempts == 1 ? 0x29 : 0x28) : asc;
        p[13] = 1;
        complete(0, 18);
    } else attempts++;
    status(0x53425355, b.tag, !sense);
    FAIL_IF(!done(ctx), "wait");
}
static int sense_result(int k, int a)
{
    u8 tur[6] = {0};
    key = k;
    asc = a;
    attempts = 0;
    return scsi_run(&b, tur, 6, 0, 0, 0, 5000, 0);
}

int probe(void)
{
    static u8 cfg[] = {9,2,39,0,1,1,0,128,50, 9,4,4,0,3,8,6,0,0,
                       7,5,0x81,2,64,0,0, 7,5,2,2,64,0,0, 7,5,0x83,3,2,0,1};
    static const struct usb_hc_ops ops = { .buf_alloc = alloc, .buf_free = release };
    static struct usb_hc hc = { .ops = &ops };
    struct usb_dev d = { .hc = &hc, .addr = 1, .cfg = cfg, .cfg_len = sizeof(cfg), .speed = USB_SPEED_FULL };
    struct usb_walk walk = { .hc = &hc };
    hc.explore.child = &d;
    hc.explore.step = EX_A6;
    FAIL_IF(usb_cfg_parse(&d) || usb_enum_step(&walk) || !logged, "cbi_iface_logged");
    d.ifs[0].protocol = 0x50;
    FAIL_IF(bbb_open(&b, &d, d.ifs), "open");
    struct bbb_cmd read, tur;
    FAIL_IF(scsi_command(&read, 0x28, &buf, 0x12345678, 1, 512) ||
            scsi_command(&tur, 0, 0, 0, 0, 0), "commands");
    bbb_start(&b, &read);
    u8 *p = slots[0];
    FAIL_IF(pending != &b.out || pending->len != 31 || le32_rd(p) != 0x43425355 ||
            le32_rd(p+8) != 512 || p[12] != 128 || p[13] || p[14] != 10 ||
            p[15] != 0x28 || le32_rd(p+17) != 0x78563412 || p[23] != 1, "cbw_layout");
    u32 tag = le32_rd(p+4);
    complete(0, 31);
    FAIL_IF(pending != &b.in || !pending->short_ok || pending->deadline_ms != 30100, "data_in_short_actual");
    complete(USB_X_SHORT, 17);
    status(0x53425355, tag, 0);
    FAIL_IF(b.actual != 17 || b.result != BBB_OK, "data_in_short_actual");
    bbb_start(&b, &read);
    FAIL_IF(le32_rd(p+4) != tag + 1, "tag_increments");
    complete(0, 31);
    complete(USB_X_STALL, 0);
    FAIL_IF(!ctrl.done || pending, "data_stall_then_csw");
    control(1, 0x81);
    complete(USB_X_STALL, 0);
    control(1, 0x81);
    complete(USB_X_STALL, 0);
    FAIL_IF(ctrl.setup.request != 255, "csw_stall_retry_once");
    reset();
    for (int i = 0; i < 3; i++) {
        bbb_start(&b, &tur);
        complete(0, 31);
        status(i ? 0x53425355 : 0, b.tag + (i == 1), i == 2 ? 2 : 0);
        if (!i) FAIL_IF(!ctrl.done, "csw_bad_signature_reset");
        if (i == 1) FAIL_IF(!ctrl.done, "csw_tag_mismatch_reset");
        if (i == 2) FAIL_IF(!ctrl.done, "phase_error_reset");
        reset();
    }
    bbb_start(&b, &tur);
    complete(USB_X_TIMEOUT, 0);
    FAIL_IF(!ctrl.done, "timeout_reset");
    reset();
    bbb_start(&b, &tur);
    complete(USB_X_CANCELLED, 0);
    FAIL_IF(ctrl.done || b.result != BBB_GONE || !bbb_idle(&b), "cancel_no_reset");

    /* Reject each submission along CBW, DATA, clear, CSW, clear, CSW, reset x3. */
    for (reject = 1; reject <= 9; reject++) {
        count = 0;
        bbb_start(&b, &read);
        if (pending) complete(0, 31);
        if (pending) complete(USB_X_STALL, 0);
        if (ctrl.done) control(1, 0x81);
        if (pending) complete(USB_X_STALL, 0);
        if (ctrl.done) control(1, 0x81);
        if (pending) complete(USB_X_TIMEOUT, 0);
        if (ctrl.done) control(255, 4);
        if (ctrl.done) control(1, 0x81);
        FAIL_IF(count != reject || !bbb_idle(&b) || b.result != BBB_ERROR, "start_fail_ends");
    }
    reject = 0;
    struct bbb_cmd c;
    FAIL_IF(scsi_command(&c, 0x12, &buf, 0, 0, 0) || c.cdb[4] != 36 || c.cdb_len != 6, "inquiry");
    FAIL_IF(scsi_command(&c, 0x25, &buf, 0, 0, 0) || c.cdb[0] != 0x25 || c.len != 8 || c.cdb_len != 10, "capacity");
    FAIL_IF(scsi_command(&c, 0x5a, &buf, 0, 0, 0) || c.cdb[2] != 63 || c.cdb[8] != 8, "mode");
    FAIL_IF(scsi_command(&c, 0x35, 0, 0, 0, 0) || bbb_start(&b, &c) || p[15] != 0x35, "sync");
    complete(0, 31);
    FAIL_IF(pending->deadline_ms != 60100, "sync_csw_timeout");
    status(0x53425355, b.tag, 0);
    FAIL_IF(sense_result(6, 0x28) != SCSI_E_CHANGED || attempts != 1, "sense_changed");
    FAIL_IF(sense_result(6, 0x129) != SCSI_E_CHANGED || attempts != 2, "reset_then_changed");
    FAIL_IF(sense_result(6, 0x29) != SCSI_E_IO || attempts != 2, "sense_reset_retried_once");
    FAIL_IF(sense_result(7, 0) != SCSI_E_PROTECT, "sense_protect");
    FAIL_IF(sense_result(2, 0x3a) != SCSI_E_NOMEDIA || sense_result(2, 4) != SCSI_E_BECOMING ||
            sense_result(5, 0) != SCSI_E_ILLEGAL, "sense_other");
    struct bbb_cmd write;
    FAIL_IF(scsi_command(&write, 0x2a, &buf, 4, 1, 512) || bbb_start(&b, &write) ||
            p[12] != 0 || p[15] != 0x2a, "write_cbw");
    complete(0, 31);
    FAIL_IF(pending != &b.out || pending->buf.va != data || pending->short_ok, "write_data");
    complete(USB_X_SHORT_NG, 256);
    reset();
    bbb_close(&b);
    FAIL_IF(bbb_start(&b, &tur) != -USB_E_HC || pending, "start_after_close_refused");
    bbb_release(&b);
    d.ifs[0].subclass = 5;
    FAIL_IF(bbb_open(&b, &d, d.ifs) || bbb_start(&b, &tur) || p[14] != 12, "atapi_cdb_12");
    for (int i = 21; i < 27; i++) FAIL_IF(p[i], "atapi_cdb_12");
    bbb_close(&b);
    FAIL_IF(bbb_idle(&b), "cancel_wait");
    complete(0, 31);
    FAIL_IF(!bbb_idle(&b) || b.result != BBB_GONE || pending, "cancel_wait");
    bbb_release(&b);
    return 0;
}
