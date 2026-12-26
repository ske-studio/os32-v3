#ifndef PC98_USB_RESIDENT_H
#define PC98_USB_RESIDENT_H
#include "sys/dev/usb/usb_core.h"

#include "platform_usb_irq.h"
void pc98_usb_resident_start(void);
void pc98_usb_tick_vprintf(u8 attr, const char *fmt, const u32 *args);
int pc98_usb_load(void);
void pc98_usb_flush_boot_log(void);
void pc98_usb_boot(void);
#endif
