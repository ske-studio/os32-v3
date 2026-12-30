/* EHCI 1.0 §§2.3.9, 4.2; FreeBSD f22d6599 controller/ehci.c:2984-3391
 * (BSD-2-Clause). The enumerator polls through both stages of reset. */
#include "sys/dev/usb/ehci_priv.h"

int ehci_rh_port(struct usb_hc *hc, u8 port, u8 op, u32 *st)
{
    if (hc->state != HC_RUNNING) return -USB_E_HC;
    if (!port || port > hc->nports || !st) return -USB_E_INVAL;
    struct ehci_mem *m = hc->hcpriv;
    struct ehci_port *p = &m->ports[port - 1];
    u32 reg = EHCI_PORTSC(port);
    u32 v = ehci_read(hc, reg);
    u32 control = v & ~EHCI_PORT_CHANGE;
    *st = 0;
    if (v & EHCI_PO) {
        if (op == USB_RH_STATUS && (v & EHCI_PORT_CHANGE))
            ehci_write(hc, reg, v); /* W1C all observed changes. */
        *st = 1u << USB_PORT_DISOWNED;
        return 0;
    }
    switch (op) {
    case USB_RH_STATUS:
        if (p->reset == 1 && usbp_ms() - p->started_ms >= 50u) {
            ehci_write(hc, reg, control & ~EHCI_PR);
            p->reset = 2;
            v = ehci_read(hc, reg);
            control = v & ~EHCI_PORT_CHANGE;
        }
        if (p->reset == 2 && !(v & EHCI_PR)) {
            p->reset = 0;
            if (!(v & EHCI_PE) && (v & EHCI_CS)) goto disown;
            p->changed = 1;
        }
        break;
    case USB_RH_RESET:
        /* Line status is valid only while the port is disabled. */
        if ((v & (EHCI_CS | EHCI_PE | EHCI_LINE)) == (EHCI_CS | EHCI_LINE_K)) goto disown;
        ehci_write(hc, reg, (control & ~EHCI_PE) | EHCI_PR);
        p->started_ms = usbp_ms();
        p->reset = 1;
        break;
    case USB_RH_DISOWN:
        if (!(v & EHCI_CS)) return -USB_E_INVAL;
disown:
        ehci_write(hc, reg, control | EHCI_PO);
        *st = 1u << USB_PORT_DISOWNED;
        return 0;
    case USB_RH_CLEAR_RESET: p->changed = 0; break;
    case USB_RH_CLEAR_CONNECT: ehci_write(hc, reg, control | EHCI_CSC); break;
    case USB_RH_CLEAR_ENABLE_CHANGE: ehci_write(hc, reg, control | EHCI_PEC); break;
    case USB_RH_CLEAR_OVER_CURRENT: ehci_write(hc, reg, control | EHCI_OCC); break;
    case USB_RH_CLEAR_ENABLE:
        ehci_write(hc, reg, control & ~(EHCI_PE | EHCI_PR));
        p->reset = 0;
        break;
    case USB_RH_SET_POWER: ehci_write(hc, reg, control | EHCI_PP); break;
    default: return -USB_E_INVAL;
    }
    if (op != USB_RH_STATUS) v = ehci_read(hc, reg);
    if (v & EHCI_CS) *st |= 1u << USB_PORT_CONNECTION;
    if (v & EHCI_PE) *st |= (1u << USB_PORT_ENABLE) | (1u << 10);
    if (v & EHCI_OCA) *st |= 1u << USB_PORT_OVER_CURRENT;
    if (v & EHCI_PP) *st |= 1u << USB_PORT_POWER;
    if (v & EHCI_CSC) *st |= 1u << USB_C_PORT_CONNECTION;
    if (v & EHCI_PEC) *st |= 1u << USB_C_PORT_ENABLE;
    if (v & EHCI_OCC) *st |= 1u << USB_C_PORT_OVER_CURRENT;
    if (p->reset) *st |= 1u << USB_PORT_RESET;
    if (p->changed) *st |= 1u << USB_C_PORT_RESET;
    return 0;
}
