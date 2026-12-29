#ifndef USB_SHELL_H
#define USB_SHELL_H
struct usb_hc;
int ohci_takeover(struct usb_hc *hc);
int usb_shell_start(void);
#include "usb_driver_contract.h"
void usb_shell_flush_boot_log(void);
#endif
