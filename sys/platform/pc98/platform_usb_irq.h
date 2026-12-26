#ifndef PLATFORM_USB_IRQ_H
#define PLATFORM_USB_IRQ_H
#define PC98_USB_HCS 3
#define USB_IRQ_SLOTS PC98_USB_HCS
struct usb_pci_fn;
int usbp_irq_line(const struct usb_pci_fn *f);
#endif
