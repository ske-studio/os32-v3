/* EHCI 1.0 §§3.5,3.6,4.8.1,4.10; FreeBSD f22d6599 controller/ehci.c:
 * 1545-1993 (BSD-2-Clause). USB_EHCI_DESIGN §6-4. */
#include "sys/dev/usb/ehci_priv.h"

static void prepare(struct ehci_qtd *td, u32 next, u32 alt, u32 flags,
                    const struct usb_dma *d, u32 off, u32 len)
{
    struct ehci_qtd_hw *hw = td->hw;
    td->len = len;
    dma_le32_put(&hw->next, next);
    dma_le32_put(&hw->altnext, alt);
    dma_le32_put(&hw->token, EHCI_ACTIVE | EHCI_CERR | flags | (len << 16));
    u32 addr = d->bus + off;
    u32 offset = addr & 4095u;
    for (u32 i = 0; i < 5; ++i) {
        u32 bus = 0;
        if (len && i * 4096 < offset + len) {
            u32 page = (addr >> 12) + i;
            bus = d->pages ? d->pages[page] : page << 12;
            if (!i) bus += offset;
        }
        dma_le32_put(&hw->buf[i], bus);
    }
}

int ehci_xfer_enter(struct usb_hc *hc, struct usb_xfer *x)
{
    struct ehci_mem *m = hc->hcpriv;
    struct ehci_xp *p = x->hcpriv;
    struct ehci_set *s = &p->sets[x->curr_set];
    struct ehci_qtd *td = s->td;
    int ctrl = x->pipe.type == USB_EP_CONTROL;
    int in = (ctrl ? x->setup.type : x->pipe.ep) & USB_DIR_IN;
    u32 stop = m->td[0].bus;
    if (ctrl) {
        if (le16_rd(x->setup.length) != x->len || x->len > EHCI_CHUNK) return -USB_E_INVAL;
        *(struct usb_setup *)s->setup.va = x->setup;
        usbp_dma_sync(&s->setup, 0, sizeof(x->setup), USBP_TO_DEV);
        p->used = x->len ? 3 : 2;
        struct ehci_qtd *status = &td[p->used - 1];
        prepare(td, td[1].bus, stop, EHCI_SETUP, &s->setup, 0, sizeof(x->setup));
        if (x->len)
            prepare(td + 1, status->bus, status->bus, EHCI_TOGGLE | (in ? EHCI_IN : EHCI_OUT),
                    &x->buf, 0, x->len);
        prepare(status, EHCI_T, stop, EHCI_TOGGLE | (x->len && in ? EHCI_OUT : EHCI_IN),
                &x->buf, 0, 0);
    } else {
        if (x->len > x->max_len) return -USB_E_INVAL;
        p->used = x->len ? 1 + (x->len - 1) / EHCI_CHUNK : 1;
        /* T would let a short IN consume the following transfer's CSW. */
        u32 alt = stop;
        for (u32 i = 0; i < p->used; ++i) {
            u32 off = i * EHCI_CHUNK;
            u32 len = x->len - off;
            u32 next = i + 1 < p->used ? td[i + 1].bus : EHCI_T;
            prepare(td + i, next, alt, in ? EHCI_IN : EHCI_OUT, &x->buf, off,
                    len > EHCI_CHUNK ? EHCI_CHUNK : len);
        }
    }
    ehci_sync(hc, 2, td->bus, p->used * sizeof(*td->hw), USBP_TO_DEV);
    struct ehci_qh *head = m->qh, *qh = s->qh;
    struct ehci_qh_hw *hw = qh->hw;
    qh->sw_next = head->sw_next;
    dma_le32_put(&hw->link, qh->sw_next->bus | EHCI_LINK_QH);
    dma_le32_put(&hw->endp, x->dev->addr | ((x->pipe.ep & 15u) << 8) | EHCI_HIGH |
                 (ctrl ? EHCI_DTC : 0) | ((u32)x->pipe.mps << 16) | (8u << 28));
    dma_le32_put(&hw->endphub, EHCI_MULT_1);
    dma_le32_put(&hw->cur, 0);
    dma_le32_put(&hw->ov.next, td->bus);
    dma_le32_put(&hw->ov.altnext, EHCI_T);
    dma_le32_put(&hw->ov.token, !ctrl && x->pipe.toggle ? EHCI_TOGGLE : 0);
    for (u32 i = 0; i < 5; ++i) dma_le32_put(&hw->ov.buf[i], 0);
    ehci_sync(hc, 0, qh->bus, sizeof(*hw), USBP_TO_DEV);
    qh->sw_next->sw_prev = qh;
    ehci_link(hc, head, qh);
    return 0;
}
