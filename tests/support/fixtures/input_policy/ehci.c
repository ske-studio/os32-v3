/* USB_EHCI_DESIGN §9. Interpret the DMA list, independently of HCD shadows. */
#include "endian_dma.h"
#include "sys/dev/usb/usb_internal.h"
#include "../fail.h"

#define START "ehci start order"
#define CTRL "ehci control with data"
#define BULK "ehci bulk 64K pages"
#define SHORT "ehci short bulk"
#define WAIT "ehci free waits for doorbell"

static u32 regs[64], heap[4096], pages[3][1024], sg[17];
static u32 stage, allocated, synced, ack, callbacks, released;
static struct usb_hc *host;
static struct usb_dev dev;
static struct usb_xfer bulk, ctrl;
static const u8 ep[] = {7, 5, 0x81, 2, 0, 2, 0};
#define CMD regs[8]
#define STS regs[9]

static void write_reg(volatile void *ptr, u32 value)
{
    volatile u32 *reg = ptr;
    if (reg == &STS) {
        FAIL_IF(value != 32 || (CMD & 64), WAIT);
        STS &= ~value;
        ack = 1;
        return;
    }
    if (reg == &CMD && (value & 64)) {
        FAIL_IF(!ack || (STS & 32) || (CMD & 64) || value != (CMD | 64), WAIT);
        ack = 0;
    } else if (reg == &regs[14]) {
        FAIL_IF(stage != 2 || value != 0x10000, START);
        stage = 3;
    } else if (reg == &regs[10]) {
        FAIL_IF(stage != 3 || value, START);
        stage = 4;
    } else if (reg == &CMD) {
        FAIL_IF(stage != 4 || value != 0x10b25, START);
        stage = 5;
    } else if (reg == &regs[24]) {
        FAIL_IF(stage != 6 || host->state != HC_RUNNING || value != 1, START);
        stage = 7;
    } else FAIL(START);
    *reg = value;
}

#define mmio_wr32_le write_reg
#include "sys/dev/usb/ehci_init.c"
#include "sys/dev/usb/ehci_unlink.c"
#undef mmio_wr32_le

int ehci_quiesce(struct usb_hc *hc, u32 *why)
{
    FAIL_IF(stage || allocated, START);
    CMD = 0xb04;
    STS = 4096;
    stage = 1;
    return 0;
}
void *usbp_mem_alloc(u32 bytes)
{
    static u32 used;
    u32 start = used;
    used += (bytes + 3) / 4;
    FAIL_IF(used > 4096, START);
    return heap + start;
}
void usbp_mem_free(void *p) { ++released; }
int usbp_dma_alloc(u32 size, u32 align, struct usb_dma *out)
{
    FAIL_IF(stage != 1 || allocated >= 3 || size != 4096 || align != 4096, START);
    *out = (struct usb_dma){0x10000 + allocated * 4096, pages[allocated], size, 0};
    ++allocated;
    return 0;
}
void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir)
{
    if (stage != 1) return;
    FAIL_IF(allocated != 3 || off || dir != USBP_TO_DEV, START);
    if (d->bus == 0x10000 && len >= 48) synced |= 1;
    if (d->bus == 0x12000 && len >= 32) synced |= 2;
}
int usbp_cfg_cmd(const struct usb_pci_fn *f, u16 set, u16 clear)
{
    u32 *q = pages[0], *t = pages[2];
    FAIL_IF(stage != 1 || synced != 3 || set != 4 || clear ||
            q[0] != 0x10002 || q[1] != 0xa000 || q[2] != (1u << 30) || q[3] ||
            q[4] != 1 || q[5] != 1 || q[6] != 64 ||
            t[0] != 1 || t[1] != 1 || t[2] != 64, START);
    stage = 2;
    return 0;
}
void usbp_udelay(u32 us)
{
    FAIL_IF(stage != 5 || us != 7813, START);
    STS = 0;
    stage = 6;
}
void usbp_log(const char *fmt, ...) {}
void usbp_mmio_unmap(const struct usb_pci_fn *f, u32 bar) { FAIL(START); }
int usbp_dma_free(struct usb_dma *d) { FAIL(START); }
void usb_hc_dead(struct usb_hc *hc, u32 why) { FAIL(START); }
u32 usbp_ms(void) { return 10; }

static u32 *queue(void)
{
    FAIL_IF(regs[14] != 0x10000, START);
    u32 link = pages[0][0];
    FAIL_IF((link & 63) != 2 || link <= 0x10002 || link >= 0x10800, START);
    u32 *q = pages[0] + ((link & ~63u) - regs[14]) / 4;
    FAIL_IF(q[0] != 0x10002, START);
    return q;
}
static u32 *descriptor(u32 bus)
{
    FAIL_IF(bus < 0x12000 || bus >= 0x13000 || (bus & 31), START);
    return pages[2] + (bus - 0x12000) / 4;
}

/* §4.10.2: a terminated alternate falls through to next even on short. */
static void execute(u32 *q, u32 left, int stall)
{
    u32 *td = descriptor(q[4]);
    FAIL_IF(!(td[2] & 128), SHORT);
    q[3] = q[4];
    td[2] = (td[2] & 0x8000ff00u) | (left << 16) | (stall ? 64 : 0);
    q[6] = td[2];
    q[4] = left && !(td[1] & 1) ? td[1] : td[0];
}
static void scan(void)
{
    host->ops->scan(host, 1);
    usb_xfer_callbacks(host);
}
static void control(void)
{
    FAIL_IF(usb_xfer_setup(&dev, 0, 0, 18, &ctrl), CTRL);
    ctrl.setup = (struct usb_setup){.type = 128, .request = 6, .length = {18}};
    ctrl.len = 18;
    ctrl.short_ok = 1;
    FAIL_IF(usb_xfer_start(&ctrl), CTRL);
    u32 *q = queue(), *td = descriptor(q[4]);
    FAIL_IF(!(q[1] & 0x4000) || td[2] != 0x80e80 || td[3] < 0x11000 ||
            td[3] > 0x11ff8 || memcmp((u8 *)pages[1] + (td[3] - 0x11000),
                                                 &ctrl.setup, 8), CTRL);
    execute(q, 0, 0);
    td = descriptor(q[4]);
    FAIL_IF(td[2] != 0x80120d80 || td[1] != td[0] || td[3] != ctrl.buf.bus, CTRL);
    execute(q, 4, 0);
    scan();
    FAIL_IF(ctrl.state != XS_ACTIVE || ctrl.actual, CTRL);
    td = descriptor(q[4]);
    FAIL_IF(td[2] != 0x80000c80 || td[0] != 1, CTRL);
    execute(q, 0, 0);
    scan();
    FAIL_IF(ctrl.state != XS_IDLE || ctrl.error != USB_X_SHORT || ctrl.actual != 14, CTRL);
}
static void full_bulk(void)
{
    FAIL_IF(usb_xfer_setup_ext(&dev, 0, ep, 65536, &bulk), BULK);
    for (u32 i = 0; i < 17; ++i) sg[i] = 0x20000 + i * 0x3000;
    bulk.buf = (struct usb_dma){4080, 0, 65536, sg};
    bulk.len = 65536;
    bulk.short_ok = 1;
    FAIL_IF(usb_xfer_start(&bulk), BULK);
    u32 *q = queue();
    FAIL_IF(q[1] != 0x82002105 || q[6], BULK);
    for (u32 i = 0; i < 4; ++i) {
        u32 *td = descriptor(q[4]);
        FAIL_IF(td[2] != 0x40000d80, BULK);
        for (u32 j = 0; j < 5; ++j)
            FAIL_IF(td[3 + j] != sg[i * 4 + j] + (j ? 0 : 4080), BULK);
        execute(q, 0, 0);
        if (!i) {
            scan();
            FAIL_IF(bulk.actual || bulk.state != XS_ACTIVE, BULK);
        }
    }
    FAIL_IF(q[4] != 1, BULK);
    scan();
    FAIL_IF(bulk.state != XS_IDLE || bulk.error || bulk.actual != 65536, BULK);
}
static void short_bulk(void)
{
    FAIL_IF(usb_xfer_start(&bulk), SHORT);
    u32 *q = queue();
    execute(q, 0, 0);
    u32 *third = descriptor(descriptor(q[4])[0]);
    execute(q, 512, 0);
    q[6] |= 1u << 31;
    if (!(q[4] & 1) && (descriptor(q[4])[2] & 128)) execute(q, 0, 0);
    FAIL_IF(q[4] != 0x12000 || !(third[2] & 128) || !(descriptor(third[0])[2] & 128), SHORT);
    scan();
    FAIL_IF(bulk.state != XS_IDLE || bulk.error != USB_X_SHORT ||
            bulk.actual != 32256 || !bulk.pipe.toggle, SHORT);
    FAIL_IF(usb_xfer_start(&bulk), SHORT);
    q = queue();
    FAIL_IF(q[6] != (1u << 31), SHORT);
    execute(q, 16384, 1);
    scan();
    FAIL_IF(bulk.state != XS_IDLE || bulk.error != USB_X_STALL || bulk.actual, SHORT);
}
static void complete(struct usb_xfer *x) { ++callbacks; }
static void round_trip(void)
{
    FAIL_IF(!(CMD & 64), WAIT);
    CMD &= ~64u;
    STS |= 32;
}
static void service(void)
{
    usb_xfer_service(host);
    usb_xfer_callbacks(host);
}
static void wait_free(struct usb_xfer *x, int timeout)
{
    callbacks = released = 0;
    x->done = complete;
    x->deadline_ms = timeout ? 10 : 0;
    FAIL_IF(usb_xfer_start(x), WAIT);
    host->ops->frame(host); /* already in flight when we unlink */
    if (timeout) service();
    usb_xfer_unsetup_begin(x);
    FAIL_IF(pages[0][0] != 0x10002 || x->actual ||
            x->error != (timeout ? USB_X_TIMEOUT : USB_X_CANCELLED), WAIT);
    for (u32 i = 0; i < 2; ++i) {
        service();
        service();
        FAIL_IF(callbacks || released || x->state != XS_DMA_DELAY, WAIT);
        round_trip();
        service();
    }
    FAIL_IF(callbacks != 1 || released, WAIT);
    service();
    service();
    FAIL_IF(released, WAIT);
    round_trip();
    service();
    FAIL_IF(released, WAIT);
    round_trip();
    service();
    FAIL_IF(!usb_xfer_unsetup_done(x) || released != 2 || callbacks != 1, WAIT);
}
int probe(void)
{
    struct usb_hcd hcd;
    FAIL_IF(ehci_module_init(&hcd) || hcd.hc_max != 1 || hcd.isr, START);
    host = hcd.hc;
    host->ops = hcd.ops;
    host->regs = regs;
    regs[0] = 32;
    regs[1] = 5;
    FAIL_IF(host->ops->start(host) || stage != 7 || host->nports != 5, START);
    dev.hc = host;
    dev.addr = 5;
    dev.ep0_mps = 64;
    control();
    full_bulk();
    short_bulk();
    wait_free(&bulk, 0);
    wait_free(&ctrl, 1);
    return 0;
}
