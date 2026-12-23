/* 期待の出所: USB_DESIGN の 2026-12-22 の追記 C1 と §4-6-2。 */
#include "sys/dev/usb/usb_internal.h"

static u32 ms;
static u16 frame_no;
static int deaths, notifications, frees;

u32 usbp_irq_save(void) { return 0; }
void usbp_irq_restore(u32 flags) {}
void *usbp_mem_alloc(u32 size)
{
    static u32 record[16];
    return size <= sizeof(record) ? record : 0;
}
void usbp_mem_free(void *p) {}
u32 usbp_ms(void) { return ms; }
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir) {}
static int buf_alloc(struct usb_hc *hc, u32 size, u32 align, struct usb_dma *out)
{
    return -USB_E_NOMEM;
}
static void buf_free(struct usb_hc *hc, struct usb_dma *d) {}
void usb_req_callbacks(struct usb_hc *hc) {}
void usb_explore_step(struct usb_hc *hc) {}
int usb_ctrl_owner_drained(struct usb_dev *d, struct usb_iface *iface) { return 1; }
void usb_hc_dead(struct usb_hc *hc, u32 why) { ++deaths; }

static u32 collect(struct usb_hc *hc) { return 0; }
static void scan(struct usb_hc *hc, u32 budget) {}
static u16 frame(struct usb_hc *hc) { return frame_no; }
static void close_xfer(struct usb_hc *hc, struct usb_xfer *x) {}
static void free_xfer(struct usb_hc *hc, struct usb_xfer *x) { ++frees; }
static void done(struct usb_xfer *x) { ++notifications; }

int probe(void)
{
    static const struct usb_hc_ops ops = {
        .buf_alloc = buf_alloc, .buf_free = buf_free,
        .intr_collect = collect, .scan = scan, .frame = frame,
        .xfer_close = close_xfer, .xfer_free = free_xfer
    };
    static struct usb_hc hc = {.ops = &ops, .state = HC_RUNNING};
    static struct usb_dev dev = {.hc = &hc};
    struct usb_xfer x = {.dev = &dev, .state = XS_ACTIVE, .done = done};

    if (usb_hc_register(&hc)) return 6;
    ms += 40;
    usb_service();
    if (hc.state != HC_RUNNING || deaths) return 1;
    frame_no += 2;
    usb_service();
    if (hc.state != HC_RUNNING || deaths) return 1;

    hc.active = &x;
    usb_xfer_stop(&x);
    ms += 40;
    usb_service();
    if (x.state != XS_DMA_DELAY || notifications || deaths) return 2;
    frame_no += 2;
    usb_service();
    if (notifications != 1 || x.state != XS_IDLE || deaths) return 3;

    usb_xfer_unsetup_begin(&x);
    usb_service();
    ms += 40;
    usb_service();
    if (frees || deaths) return 4;
    frame_no += 2;
    usb_service();
    if (frees != 1 || !usb_xfer_unsetup_done(&x) || deaths) return 5;
    return 0;
}
