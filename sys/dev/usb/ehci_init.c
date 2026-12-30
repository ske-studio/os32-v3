/* USB_EHCI_DESIGN §§6-1,6-5; EHCI 1.0 §4.1; FreeBSD f22d6599
 * controller/ehci.c:227-343,500-527 (BSD-2-Clause). */
#include "sys/dev/usb/ehci_priv.h"

static void ehci_kill(struct usb_hc *hc)
{
    ehci_write(hc, EHCI_USBINTR, 0);
    ehci_write(hc, EHCI_USBCMD, 0);
    usbp_cfg_cmd(&hc->pci, 0, EHCI_BM);
}

static int ehci_start(struct usb_hc *hc)
{
    if (hc->state == HC_DEAD) return -USB_E_HC;
    volatile u8 *cap = hc->regs;
    u32 hcc = mmio_rd32_le(cap + EHCI_HCC);
    u32 hcs = mmio_rd32_le(cap + EHCI_HCS);
    u32 why;
    int rc = -USB_E_HC;
    hc->nports = hcs & 15u;
    if ((hcc & 1) || !hc->nports || ehci_quiesce(hc, &why) < 0) goto fail;
    hc->state = HC_STARTING;
    rc = ehci_dmamem_init(hc);
    if (rc < 0) goto fail;

    struct ehci_mem *m = hc->hcpriv;
    for (u32 i = 0; i < hc->nports; ++i) m->ports[i] = (struct ehci_port){0};

    /* A failed command readback can follow a successful BM write. */
    if (usbp_cfg_cmd(&hc->pci, EHCI_BM, 0) < 0) goto dead;
    ehci_write(hc, EHCI_ASYNCLISTADDR, hc->dma[0].bus);
    ehci_write(hc, EHCI_USBINTR, 0);
    u32 keep = ehci_read(hc, EHCI_USBCMD) & EHCI_FLS_PARK;
    ehci_write(hc, EHCI_USBCMD, keep | EHCI_ITC_1 | EHCI_ASE | EHCI_RS);
    for (u32 i = 0; i < 100; ++i) {
        usbp_udelay(7813);
        if (!(ehci_read(hc, EHCI_USBSTS) & EHCI_HCH)) {
            hc->state = HC_RUNNING;
            usbp_log("[usb] ehci %u:%u.%u ports=%u hcs=%08x hcc=%08x",
                     hc->pci.bus, hc->pci.dev, hc->pci.fn, hc->nports, hcs, hcc);
            ehci_write(hc, EHCI_CONFIGFLAG, 1);
            if (hcs & EHCI_PPC)
                for (u32 p = 1; p <= hc->nports; ++p)
                    ehci_write(hc, EHCI_PORTSC(p), EHCI_PP);
            return 0;
        }
    }
dead:
    usb_hc_dead(hc, USB_WHY_START);
    return -USB_E_HC;
fail:
    for (u32 i = 0; i < USB_HC_DMA_MAX; ++i) {
        if (hc->dma[i].va) usbp_dma_free(&hc->dma[i]);
        hc->dma[i] = (struct usb_dma){0};
    }
    if (hc->hcpriv) usbp_mem_free(hc->hcpriv);
    hc->hcpriv = NULL;
    usbp_mmio_unmap(&hc->pci, 0);
    hc->regs = NULL;
    if (hc->state != HC_DEAD) hc->state = HC_OFF;
    return rc;
}

static u32 ehci_intr_collect(struct usb_hc *hc)
{
    u32 status = ehci_read(hc, EHCI_USBSTS) & (EHCI_HSE | EHCI_PCD | EHCI_INT | EHCI_ERRINT);
    if (status) ehci_write(hc, EHCI_USBSTS, status);
    return (status & EHCI_HSE ? USB_HCI_ERR : 0) |
           (status & EHCI_PCD ? USB_HCI_ROOT : 0) |
           (status & (EHCI_INT | EHCI_ERRINT) ? USB_HCI_DONE : 0);
}

const struct usb_hc_ops ehci_ops = {
    .buf_alloc = ehci_buf_alloc, .buf_free = ehci_buf_free,
    .start = ehci_start, .kill = ehci_kill, .intr_collect = ehci_intr_collect,
    .rh_port = ehci_rh_port,
    .scan = ehci_scan, .xfer_alloc = ehci_xfer_alloc, .xfer_free = ehci_xfer_free,
    .xfer_enter = ehci_xfer_enter, .xfer_close = ehci_xfer_close, .frame = ehci_frame
};
