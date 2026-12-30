#ifndef EHCI_PRIV_H
#define EHCI_PRIV_H
#include "usb_driver_contract.h"
#include "endian_dma.h"
#include "sys/dev/usb/usb_core.h"
#include "sys/dev/usb/ehci_regs.h"

#define EHCI_CHUNK 16384u
#define EHCI_QHS 32u
#define EHCI_TDS 128u
#define EHCI_SMALL 48u
#define EHCI_BM 4u

struct ehci_qtd_hw { le32_t next, altnext, token, buf[5]; };
struct ehci_qh_hw { le32_t link, endp, endphub, cur; struct ehci_qtd_hw ov; };
STATIC_ASSERT(sizeof(struct ehci_qtd_hw) == 32, ehci_qtd_size);
STATIC_ASSERT(sizeof(struct ehci_qh_hw) == 48, ehci_qh_size);
struct ehci_qtd { struct ehci_qtd_hw *hw; u32 bus, len; };
struct ehci_qh { struct ehci_qh_hw *hw; u32 bus; struct ehci_qh *sw_next, *sw_prev; };
struct ehci_set { struct ehci_qh *qh; struct ehci_qtd *td; u8 ntd; struct usb_dma setup; };
struct ehci_xp { struct ehci_set sets[USB_DMA_SETS]; u8 used; };
struct ehci_port { u32 started_ms; u8 reset, changed; };
struct ehci_mem {
    struct ehci_port ports[USB_RH_PORTS_MAX];
    struct ehci_qh qh[EHCI_QHS];
    struct ehci_qtd td[EHCI_TDS];
    u32 busy[USB_CFG_BUF_MAX + EHCI_SMALL];
    u16 frame;
    volatile u8 *op;
};

static inline u32 ehci_read(struct usb_hc *hc, u32 reg)
{
    struct ehci_mem *m = hc->hcpriv;
    return mmio_rd32_le(m->op + reg);
}
static inline void ehci_write(struct usb_hc *hc, u32 reg, u32 value)
{
    struct ehci_mem *m = hc->hcpriv;
    mmio_wr32_le(m->op + reg, value);
}
static inline void ehci_sync(struct usb_hc *hc, u32 page, u32 bus, u32 size, int dir)
{
    struct usb_dma *d = &hc->dma[page];
    usbp_dma_sync(d, bus - d->bus, size, dir);
}
static inline void ehci_link(struct usb_hc *hc, struct ehci_qh *prev, struct ehci_qh *next)
{
    prev->sw_next = next;
    next->sw_prev = prev;
    dma_le32_put(&prev->hw->link, next->bus | EHCI_LINK_QH);
    ehci_sync(hc, 0, prev->bus, sizeof(le32_t), USBP_TO_DEV);
}

extern const struct usb_hc_ops ehci_ops;
int ehci_rh_port(struct usb_hc *, u8, u8, u32 *);
int ehci_quiesce(struct usb_hc *, u32 *);
int ehci_dmamem_init(struct usb_hc *);
int ehci_buf_alloc(struct usb_hc *, u32, u32, struct usb_dma *);
void ehci_buf_free(struct usb_hc *, struct usb_dma *);
int ehci_xfer_alloc(struct usb_hc *, struct usb_xfer *);
void ehci_xfer_free(struct usb_hc *, struct usb_xfer *);
int ehci_xfer_enter(struct usb_hc *, struct usb_xfer *);
void ehci_xfer_close(struct usb_hc *, struct usb_xfer *);
void ehci_scan(struct usb_hc *, u32);
u16 ehci_frame(struct usb_hc *);
#endif
