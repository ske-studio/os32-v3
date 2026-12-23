#include "sys/dev/usb/usb_core.h"
#include "sys/hal/input/keymap.h"

u8 hid_kbd_order(u8 usage)
{
    const KmHidExtensions *ext = usb_input_keymap()->extensions;
    return (ext->order[usage >> 2] >> ((usage & 3) * 2)) & 3;
}

int hid_kbd_repeatable(u8 usage)
{
    return km_hid_repeatable(usb_input_keymap(), usage);
}
