/* USB_EHCI_DESIGN §6-3. A non-null shadow hw pointer reserves a slot. */
#include "sys/dev/usb/ehci_priv.h"

static struct ehci_qh *take_qh(struct usb_hc *hc)
{
    struct ehci_mem *m = hc->hcpriv;
    for (u32 i = 0; i < EHCI_QHS; ++i) {
        if (m->qh[i].hw) continue;
        m->qh[i].hw = (void *)((u8 *)hc->dma[0].va + i * 64);
        m->qh[i].bus = hc->dma[0].bus + i * 64;
        return &m->qh[i];
    }
    return NULL;
}

static struct ehci_qtd *take_td(struct usb_hc *hc, u32 count)
{
    struct ehci_mem *m = hc->hcpriv;
    u32 run = 0;
    for (u32 i = 0; i < EHCI_TDS; ++i) {
        run = m->td[i].hw ? 0 : run + 1;
        if (run != count) continue;
        u32 first = i + 1 - count;
        for (u32 j = first; j <= i; ++j) {
            m->td[j].hw = (struct ehci_qtd_hw *)hc->dma[2].va + j;
            m->td[j].bus = hc->dma[2].bus + j * sizeof(struct ehci_qtd_hw);
        }
        return &m->td[first];
    }
    return NULL;
}

int ehci_dmamem_init(struct usb_hc *hc)
{
    struct ehci_mem *m = usbp_mem_alloc(sizeof(*m));
    if (!m) return -USB_E_NOMEM;
    hc->hcpriv = m;
    m->frame = 0;
    m->op = (volatile u8 *)hc->regs + (mmio_rd32_le((volatile u8 *)hc->regs + EHCI_CAPLENGTH) & 0xffu);
    for (u32 i = 0; i < EHCI_QHS; ++i) m->qh[i].hw = NULL;
    for (u32 i = 0; i < EHCI_TDS; ++i) m->td[i].hw = NULL;
    for (u32 i = 0; i < USB_CFG_BUF_MAX + EHCI_SMALL; ++i) m->busy[i] = 0;
    for (u32 i = 0; i < USB_HC_DMA_MAX; ++i) {
        struct usb_dma *d = &hc->dma[i];
        if (usbp_dma_alloc(USB_DMA_PAGE_SIZE, USB_DMA_PAGE_SIZE, d) < 0)
            return -USB_E_NOMEM;
        if (d->size != USB_DMA_PAGE_SIZE || (d->bus & (USB_DMA_PAGE_SIZE - 1)))
            return -USB_E_NOMEM;
    }
    struct ehci_qtd *td = take_td(hc, 1);
    struct ehci_qh *head = take_qh(hc);
    dma_le32_put(&td->hw->next, EHCI_T);
    dma_le32_put(&td->hw->altnext, EHCI_T);
    dma_le32_put(&td->hw->token, EHCI_HALTED);
    head->sw_prev = head->sw_next = head;
    dma_le32_put(&head->hw->link, head->bus | EHCI_LINK_QH);
    dma_le32_put(&head->hw->endp, EHCI_HIGH | EHCI_HEAD);
    dma_le32_put(&head->hw->endphub, EHCI_MULT_1);
    dma_le32_put(&head->hw->cur, 0);
    dma_le32_put(&head->hw->ov.next, EHCI_T);
    dma_le32_put(&head->hw->ov.altnext, EHCI_T);
    dma_le32_put(&head->hw->ov.token, EHCI_HALTED);
    for (u32 i = 0; i < 5; ++i) {
        dma_le32_put(&td->hw->buf[i], 0);
        dma_le32_put(&head->hw->ov.buf[i], 0);
    }
    ehci_sync(hc, 2, td->bus, sizeof(*td->hw), USBP_TO_DEV);
    ehci_sync(hc, 0, head->bus, sizeof(*head->hw), USBP_TO_DEV);
    return 0;
}

int ehci_buf_alloc(struct usb_hc *hc, u32 size, u32 align, struct usb_dma *out)
{
    struct ehci_mem *m = hc->hcpriv;
    if (hc->state == HC_DEAD) return -USB_E_HC;
    if (!m || !size || !align || (align & (align - 1))) return -USB_E_INVAL;
    u32 small = size <= USB_CTRL_BUF_SIZE && align <= USB_CTRL_BUF_SIZE;
    u32 first = small ? USB_CFG_BUF_MAX : 0;
    u32 count = small ? EHCI_SMALL : USB_CFG_BUF_MAX;
    u32 unit = small ? USB_CTRL_BUF_SIZE : USB_CFG_MAX;
    if (size > unit || align > unit) return -USB_E_NOMEM;
    for (u32 i = 0; i < count; ++i) {
        if (m->busy[first + i]) continue;
        m->busy[first + i] = 1;
        u32 off = first * USB_CFG_MAX + i * unit;
        *out = (struct usb_dma){hc->dma[1].bus + off, (u8 *)hc->dma[1].va + off, unit, NULL};
        for (u32 j = 0; j < unit / 4; ++j) ((u32 *)out->va)[j] = 0;
        return 0;
    }
    return -USB_E_NOMEM;
}

void ehci_buf_free(struct usb_hc *hc, struct usb_dma *d)
{
    struct ehci_mem *m = hc->hcpriv;
    if (!m || hc->state == HC_DEAD || !d->va) return;
    u32 off = d->bus - hc->dma[1].bus;
    u32 base = USB_CFG_BUF_MAX * USB_CFG_MAX;
    if (off >= USB_DMA_PAGE_SIZE) return;
    u32 i = off < base ? off / USB_CFG_MAX : USB_CFG_BUF_MAX + (off - base) / USB_CTRL_BUF_SIZE;
    m->busy[i] = 0;
    *d = (struct usb_dma){0};
}

void ehci_xfer_free(struct usb_hc *hc, struct usb_xfer *x)
{
    struct ehci_xp *p = x->hcpriv;
    if (!p || hc->state == HC_DEAD) return;
    for (u32 i = 0; i < USB_DMA_SETS; ++i) {
        struct ehci_set *s = &p->sets[i];
        if (s->qh) s->qh->hw = NULL;
        for (u32 j = 0; j < s->ntd; ++j) s->td[j].hw = NULL;
        if (s->setup.va) ehci_buf_free(hc, &s->setup);
    }
    usbp_mem_free(p);
    x->hcpriv = NULL;
}

int ehci_xfer_alloc(struct usb_hc *hc, struct usb_xfer *x)
{
    int ctrl = x->pipe.type == USB_EP_CONTROL;
    if (!ctrl && (x->pipe.type != USB_EP_BULK || x->max_len > USB_BULK_MAX))
        return -USB_E_INVAL;
    u32 n = ctrl ? 3 : x->max_len ? 1 + (x->max_len - 1) / EHCI_CHUNK : 1;
    struct ehci_xp *p = usbp_mem_alloc(sizeof(*p));
    if (!p) return -USB_E_NOMEM;
    x->hcpriv = p;
    for (u32 i = 0; i < USB_DMA_SETS; ++i) {
        p->sets[i].qh = NULL;
        p->sets[i].ntd = 0;
        p->sets[i].setup.va = NULL;
    }
    for (u32 i = 0; i < USB_DMA_SETS; ++i) {
        struct ehci_set *s = &p->sets[i];
        s->qh = take_qh(hc);
        s->td = take_td(hc, n);
        if (s->td) s->ntd = n;
        if (!s->qh || !s->td || (ctrl && ehci_buf_alloc(hc, sizeof(x->setup),
                USB_DMA_BLOCK_SIZE, &s->setup) < 0)) {
            ehci_xfer_free(hc, x);
            return -USB_E_NOMEM;
        }
    }
    return 0;
}
