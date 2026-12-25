#include "hid_report.h"
#include "usb_driver_contract.h"
#include "sys/dev/usb/usb_core.h"

int usb_module_init(struct usb_core_api *out)
{
    *out = (struct usb_core_api){
        .hc_register = usb_hc_register, .service = usb_service,
        .class_register = usb_class_register, .hc_dead = usb_hc_dead,
        .xfer_setup = usb_xfer_setup,
        .xfer_setup_ext = usb_xfer_setup_ext,
        .xfer_start = usb_xfer_start,
        .xfer_unsetup_begin = usb_xfer_unsetup_begin,
        .ctrl_async = usb_ctrl_async,
        .ctrl_cancel_owner = usb_ctrl_cancel_owner,
        .hid_parse = hid_parse,
        .hid_read = hid_read
    };
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(struct usb_core_api *);
} usb_module_ops = {1, usb_module_init};
