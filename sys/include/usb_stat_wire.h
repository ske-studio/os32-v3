#ifndef OS32_USB_STAT_WIRE_H
#define OS32_USB_STAT_WIRE_H

/* Private kdebug_call payload, native word order on both machines. */
#define USB_STAT_OP 0x55534201u
struct usb_stat {
    unsigned hosts, ports, connected, devices, hid, failed;
};
#endif
