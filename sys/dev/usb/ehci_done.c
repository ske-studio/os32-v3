/* USB_EHCI_DESIGN §6-4; FreeBSD f22d6599 controller/ehci.c:
 * 1093-1188,1318-1379 (BSD-2-Clause). */
#include "sys/dev/usb/ehci_priv.h"

static void check(struct usb_hc *hc, struct usb_xfer *x)
{
    struct ehci_xp *p = x->hcpriv;
    struct ehci_set *s = &p->sets[x->curr_set];
    int ctrl = x->pipe.type == USB_EP_CONTROL;
    u32 actual = 0;
    int error = USB_X_OK;
    ehci_sync(hc, 0, s->qh->bus, sizeof(*s->qh->hw), USBP_TO_CPU);
    if (dma_le32_get(&s->qh->hw->ov.token) & EHCI_ACTIVE) return;
    ehci_sync(hc, 2, s->td->bus, p->used * sizeof(*s->td->hw), USBP_TO_CPU);
    for (u32 i = 0; i < p->used; ++i) {
        struct ehci_qtd *td = &s->td[i];
        u32 token = dma_le32_get(&td->hw->token);
        if (token & EHCI_ACTIVE) return;
        u32 left = (token >> 16) & 0x7fffu;
        if (!ctrl || (i == 1 && p->used == 3)) actual += td->len - left;
        if (token & EHCI_HALTED) {
            error = !(token & EHCI_CERR) || (token & (EHCI_BABBLE | EHCI_BUFERR)) ?
                    USB_X_IO : USB_X_STALL;
            break;
        }
        if (left) {
            error = x->short_ok ? USB_X_SHORT : USB_X_SHORT_NG;
            if (!ctrl) break;
        }
    }
    x->actual = actual;
    x->error = error;
    if (!ctrl) {
        /* The first read can precede the HC loading the first qTD. */
        ehci_sync(hc, 0, s->qh->bus, sizeof(*s->qh->hw), USBP_TO_CPU);
        x->pipe.toggle = !!(dma_le32_get(&s->qh->hw->ov.token) & EHCI_TOGGLE);
    }
    ehci_xfer_close(hc, x);
    x->state = XS_CB_PENDING;
}

void ehci_scan(struct usb_hc *hc, u32 budget)
{
    if (hc->state != HC_RUNNING || !hc->active) return;
    struct usb_xfer *first = hc->scan_next ? hc->scan_next : hc->active;
    struct usb_xfer *x = first;
    do {
        if (!budget--) break;
        if (x->state == XS_ACTIVE) check(hc, x);
        x = x->next ? x->next : hc->active;
    } while (x != first);
    hc->scan_next = x;
}
