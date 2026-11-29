#ifndef PLATFORM_USB_STAT_H
#define PLATFORM_USB_STAT_H
#include "usb_stat_contract.h"

struct usb_hc;
/* Only the resident dispatcher constructs this view, with IRQs masked. */
struct usb_stat_view {
    const struct usb_hc *hosts;
    unsigned count;
    struct usb_stat *out;
};
void platform_usb_stat_view(struct usb_stat_view *view);
#endif
