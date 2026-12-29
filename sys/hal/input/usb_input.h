#ifndef USB_INPUT_H
#define USB_INPUT_H
#include "types.h"

void usb_input_usage(u8 handle, u8 usage, int down, int repeat);
int usb_input_keyboard_available(void);
int usb_input_mouse_available(void);
#endif
