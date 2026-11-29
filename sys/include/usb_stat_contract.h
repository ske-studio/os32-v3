#ifndef OS32_USB_STAT_CONTRACT_H
#define OS32_USB_STAT_CONTRACT_H

/* Shell and kdebug_call command payload, native word order on both machines. */
#define USB_STAT_OP 0x55534201u
struct usb_stat {
    unsigned hosts, ports, connected, devices, hid, failed;
};
#endif
