#ifndef USB_PARTS_H
#define USB_PARTS_H
#include "usb_driver_contract.h"
#include "sys/dev/usb/usb_core.h"
#include "sys/kern/module/module_runtime.h"

/* Valid after both modules have reached RUNNING. */
extern struct usb_core_api usb_core;
extern struct usb_hcd usb_hcd;
int usb_load(void);
int usb_parts_load(const struct module_request *q, u32 n);
int usb_parts_hc_start(struct usb_hc *hc);
#endif
