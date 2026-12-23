#include "sys/hal/input/in2_int.h"
#include "sys/hal/input/usb_input.h"
#include "usb_platform.h"
#include "sys/hal/input/keymap.h"

#ifdef KBOOT_USB_KEY_TRACE
#include "port_service.h"
/* The acceptance driver synchronizes QMP input with ESCC, independently of LAN. */
static void key_trace(const char *prefix, u8 src, u8 sc, u8 usage, const char *suffix)
{
    static const char hex[] = "0123456789abcdef";
    while (*prefix) port_putchar_kapi(*prefix++);
    port_putchar_kapi('0' + src); /* source slots are 1..4 */
    const char *field = " sc=";
    while (*field) port_putchar_kapi(*field++);
    port_putchar_kapi(hex[sc >> 4]);
    port_putchar_kapi(hex[sc & 15]);
    while (*suffix) port_putchar_kapi(*suffix++);
    field = " usage=";
    while (*field) port_putchar_kapi(*field++);
    port_putchar_kapi(hex[usage >> 4]);
    port_putchar_kapi(hex[usage & 15]);
    port_putchar_kapi('\n');
}

void usbp_input_key_trace(u8 src, u8 usage, int down, int repeat)
{
    if (repeat)
        key_trace("USB REPEAT src=", src, hid_jp_backend.compat_sc[usage], usage, "");
    else
        key_trace("USB KEY src=", src, hid_jp_backend.compat_sc[usage], usage, down ? " down=1" : " down=0");
}
#endif

void usbp_input_wheel(u8 handle, i16 delta)
{
    usb_input_wheel(handle, delta);
}

void usbp_input_mouse(u8 handle, i16 dx, i16 dy, u8 buttons)
{
    if (usb_input_mouse(handle, dx, dy, buttons))
        usbp_log("USB MOUSE src=%u dx=%d dy=%d b=%x", handle, dx, dy, buttons);
}

void usbp_input_release(int kind, u8 handle)
{
    if (!usb_input_release(kind, handle)) return;
    if (kind == USBP_INPUT_MOUSE && !usb_input_mouse_available()) {
        i16 x, y;
        mouse_ext_read_legacy(&x, &y);
    }
    usbp_log("USB RELEASE kind=%d src=%u", kind, handle);
}
