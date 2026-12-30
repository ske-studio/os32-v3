/* USB_STORAGE_DESIGN §10. Complete the hardware TD chain one frame at a time. */
#include "sys/dev/usb/ohci_internal.h"
#include "sys/dev/usb/usb_internal.h"
#include "../fail.h"

static u32 heap[8192], regs[64], used;
static u8 data[65537], pages[USB_HC_DMA_MAX][4096];
static u32 sg[USB_SG_PAGES];
static u16 frame;
static struct usb_xfer x;
static int cleared;

void *usbp_mem_alloc(u32 size)
{
    u32 start = used;
    used += (size + 3) / 4;
    FAIL_IF(used > sizeof(heap) / 4, "fixture_heap");
    return heap + start;
}
void usbp_mem_free(void *p) {}
int usbp_dma_alloc(u32 size, u32 align, struct usb_dma *out)
{
    static unsigned i;
    FAIL_IF(i >= USB_HC_DMA_MAX, "fixture_pages");
    *out = (struct usb_dma){ 0x10000 + i * 4096, pages[i], size, 0 };
    ++i;
    return 0;
}
int usbp_dma_free(struct usb_dma *d) { return 0; }
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir) {}
u32 usbp_ms(void) { return frame; }
static u16 now(struct usb_hc *hc) { return frame; }
static void release(struct usb_hc *hc, struct usb_dma *d)
{
    FAIL_IF(d->va == data, "ext_buf_kept");
    ohci_buf_free(hc, d);
}
int usb_ctrl_async(struct usb_dev *d, struct usb_iface *owner, const struct usb_setup *s,
                   struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx)
{
    const u8 expected[] = { 2, 1, 0, 0, 0x81, 0, 0, 0 };
    for (unsigned i = 0; i < sizeof(expected); ++i)
        FAIL_IF(((const u8 *)s)[i] != expected[i], "stall_clear_halt_toggle");
    cleared = 1;
    return 0;
}

static void transfer(struct usb_hc *hc, u32 error)
{
    FAIL_IF(usb_xfer_start(&x), "bulk_start");
    struct ohci_xp *p = x.hcpriv;
    struct ohci_td *td = p->cur;
    int in = x.pipe.ep & USB_DIR_IN;
    for (unsigned i = 0; i < 16; ++i) {
        FAIL_IF(!td, "bulk_chain");
        u32 flags = dma_le32_get(&td->hw->flags);
        u32 bus = in ? sg[i] + 4080 : 0x20000 + 4096 * i;
        u32 end = in ? sg[i + 1] + 4079 : bus + 4095;
        FAIL_IF(dma_le32_get(&td->hw->cbp) != bus ||
                dma_le32_get(&td->hw->be) != end ||
                dma_le32_get(&td->hw->nexttd) != (i == 15 ? 0 : td[1].bus), "bulk_chain");
        u32 mask = OHCI_TD_IN | OHCI_TD_OUT | OHCI_TD_ROUND;
        if (in) {
            FAIL_IF((flags & mask) != (OHCI_TD_IN | (i == 15 ? OHCI_TD_ROUND : 0)), "bulk_in_64k");
        } else {
            FAIL_IF((flags & mask) != OHCI_TD_OUT, "bulk_out_64k");
        }
        u32 cc = i == 1 ? error : 0;
        dma_le32_put(&td->hw->flags, cc << OHCI_TD_CC_SHIFT);
        dma_le32_put(&td->hw->cbp, cc ? sg[i + 1] + 1 : 0);
        if (cc) break;
        td = td->sw_next;
    }
    dma_le32_put(&p->ed->headp, error ? OHCI_HALTED | OHCI_TOGGLECARRY : 0);
    ++frame;
    ohci_scan(hc, 1);
    usb_xfer_callbacks(hc);
    FAIL_IF(x.state != XS_IDLE, "bulk_completion");
    if (!error) {
        FAIL_IF(x.error || x.actual != 65536, "bulk_length");
    } else if (error == OHCI_CC_DATA_UNDERRUN) {
        FAIL_IF(x.actual != 4113 || x.error != USB_X_SHORT, "bulk_short_mid_td");
    } else {
        FAIL_IF(x.error != USB_X_STALL || !x.pipe.toggle || usb_clear_halt(&x, 0, 0) ||
                !cleared || x.pipe.toggle, "stall_clear_halt_toggle");
    }
}

int probe(void)
{
    static const struct usb_hc_ops ops = {
        .buf_alloc = ohci_buf_alloc, .buf_free = release, .frame = now,
        .xfer_alloc = ohci_xfer_alloc, .xfer_free = ohci_xfer_free,
        .xfer_enter = ohci_xfer_enter, .xfer_close = ohci_xfer_close
    };
    struct usb_hc hc = { .ops = &ops, .regs = regs, .state = HC_RUNNING };
    struct usb_dev dev = { .hc = &hc, .state = DEV_CONFIGURED };
    u8 ep[] = { 7, 5, 0x81, 2, 64, 0, 0 };
    FAIL_IF(usb_dmamem_init(&hc), "dma_setup");
    for (unsigned i = 0; i < USB_SG_PAGES; ++i) sg[i] = 0x40000 + 8192 * i;
    for (int in = 1; in >= 0; --in) {
        ep[2] = in ? 0x81 : 1;
        FAIL_IF(usb_xfer_setup_ext(&dev, 0, ep, 65537, &x) != -USB_E_INVAL, "bulk_limit");
        FAIL_IF(usb_xfer_setup_ext(&dev, 0, ep, 65536, &x) || x.buf.va, "ext_setup");
        x.buf = (struct usb_dma){ 0x20000, data, 65537, 0 };
        x.len = 65537;
        FAIL_IF(usb_xfer_start(&x) != -USB_E_INVAL || x.curr_set, "ext_len_over_max");
        if (in) x.buf = (struct usb_dma){ 4080, 0, 65536, sg };
        x.len = 65536;
        x.short_ok = 1;
        transfer(&hc, 0);
        if (in) {
            transfer(&hc, OHCI_CC_DATA_UNDERRUN);
            transfer(&hc, OHCI_CC_STALL);
        }
        usb_xfer_unsetup_begin(&x);
        usb_xfer_service(&hc);
        frame += 2;
        usb_xfer_service(&hc);
        FAIL_IF(!usb_xfer_unsetup_done(&x), "ext_buf_kept");
    }
    return 0;
}
