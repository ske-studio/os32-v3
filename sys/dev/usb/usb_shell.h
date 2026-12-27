#ifndef USB_SHELL_H
#define USB_SHELL_H
struct usb_hc;
int ohci_takeover(struct usb_hc *hc);
int usb_shell_start(void);
struct usb_tick_counts;
void usb_shell_tick_counts(struct usb_tick_counts *out);
void usb_shell_flush_boot_log(void);
#endif
