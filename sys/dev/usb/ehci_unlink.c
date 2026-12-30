/* EHCI 1.0 §4.8.2; USB_EHCI_DESIGN §6-4 D7. */
#include "sys/dev/usb/ehci_priv.h"

void ehci_xfer_close(struct usb_hc *hc, struct usb_xfer *x)
{
    struct ehci_xp *p = x->hcpriv;
    struct ehci_qh *qh = p->sets[x->curr_set].qh;
    ehci_link(hc, qh->sw_prev, qh->sw_next);
}

u16 ehci_frame(struct usb_hc *hc)
{
    struct ehci_mem *m = hc->hcpriv;
    u32 cmd = ehci_read(hc, EHCI_USBCMD);
    if (!(cmd & EHCI_IAAD)) {
        ehci_write(hc, EHCI_USBSTS, EHCI_IAA);
        ehci_write(hc, EHCI_USBCMD, cmd | EHCI_IAAD);
        ++m->frame;
    }
    return m->frame;
}
