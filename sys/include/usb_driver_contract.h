#ifndef USB_DRIVER_CONTRACT_H
#define USB_DRIVER_CONTRACT_H
#include "types.h"

struct usb_tick_counts;
void usb_shell_tick_counts(struct usb_tick_counts *out);
struct usb_hc;
struct usb_hc_ops;
struct usb_class;
struct usb_dev;
struct usb_iface;
struct usb_xfer;
struct usb_setup;
struct usb_dma;
struct usb_ctrl_req;
struct hid_report;

struct usb_core_api {
    int (*hc_register)(struct usb_hc *);
    void (*service)(void);
    void (*class_register)(const struct usb_class *);
    void (*hc_dead)(struct usb_hc *, u32 why);
    int (*xfer_setup)(struct usb_dev *d, struct usb_iface *f, const u8 *epd, u32 size, struct usb_xfer *x);
    int (*xfer_start)(struct usb_xfer *x);
    void (*xfer_unsetup_begin)(struct usb_xfer *x);
    int (*ctrl_async)(struct usb_dev *d, struct usb_iface *f, const struct usb_setup *s,
                      struct usb_dma *b, u32 off, void (*done)(struct usb_ctrl_req *), void *ctx);
    void (*ctrl_cancel_owner)(struct usb_dev *d, struct usb_iface *f);
    int (*hid_parse)(struct hid_report *r, const u8 *data, u32 len, u32 app);
    int (*hid_read)(const struct hid_report *r, const u8 *data, u32 len,
                    int (*emit)(void *, u32, long long, u32), void *ctx);
    int (*xfer_setup_ext)(struct usb_dev *d, struct usb_iface *f, const u8 *epd, u32 max_len, struct usb_xfer *x);
};

struct usb_hcd {
    const struct usb_hc_ops *ops;
    int (*isr)(void *);
    struct usb_hc *hc;
    u32 hc_max;
};

int usb_module_init(struct usb_core_api *out);
int ohci_module_init(struct usb_hcd *out);
int ehci_module_init(struct usb_hcd *out);
int usbkbd_module_init(const struct usb_class **out);
int usbstor_module_init(const struct usb_class **out);
int usbmouse_module_init(const struct usb_class **out);
int xgip_module_init(const struct usb_class **out);
int hidpad_module_init(const struct usb_class **out);

/* The input HAL reports a released device; USB owns the log queue. */
void usbp_log(const char *fmt, ...);

#endif
