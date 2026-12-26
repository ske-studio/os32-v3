#ifndef PLATFORM_USB_IRQ_H
#define PLATFORM_USB_IRQ_H
#define PM_USB_CONTROLLERS 3u
#define USB_IRQ_SLOTS PM_USB_CONTROLLERS
struct usb_pci_fn;
int usbp_irq_line(const struct usb_pci_fn *f);
#endif
