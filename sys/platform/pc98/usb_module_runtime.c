/* Resident input adapters for the USB class modules. */
#include "usb_platform.h"
#include "sys/hal/input/usb_input.h"

int usbp_input_src_alloc(int kind)
{
    return usb_input_alloc(kind);
}

void usbp_input_wheel(u8 handle, i16 delta)
{
    usb_input_wheel(handle, delta);
}

void usbp_input_mouse(u8 handle, i16 dx, i16 dy, u8 buttons)
{
    usb_input_mouse(handle, dx, dy, buttons);
}

void usbp_input_release(int kind, u8 handle)
{
    usb_input_release(kind, handle);
}
