#include "usb_driver_contract.h"
#include "usb_input.h"
#include "usb_platform.h"
#include "in2_int.h"
#include "keymap.h"

/* USB callbacks serialize allocation, delivery and release. */
struct usb_source { u8 src; u16 generation; };
static struct usb_source slots[2][4];

static struct usb_source *lookup(int kind, u8 handle)
{
    if ((unsigned)kind >= 2 || handle < 1 || handle > 4) return 0;
    struct usb_source *s = &slots[kind][handle - 1];
    return s->src ? s : 0;
}

const KmBackend *usb_input_keymap(void)
{
    return &hid_jp_backend;
}

int usbp_input_src_alloc(int kind)
{
    if ((unsigned)kind >= 2) return -1;
    for (unsigned i = 0; i < 4; ++i) {
        if (slots[kind][i].src) continue;
        u16 gen;
        int src = input_src_register(kind == USBP_INPUT_KBD ? INPUT_KIND_KBD : INPUT_KIND_MOUSE,
                                     INPUT_ORIGIN_USB, &gen);
        if (src < 0) return src;
        if (kind == USBP_INPUT_KBD && km_source_bind(src, gen, KM_MAP_HID)) {
            input_src_release(src, gen);
            return -1;
        }
        slots[kind][i] = (struct usb_source){src, gen};
        return i + 1;
    }
    return -1;
}

void usb_input_usage(u8 handle, u8 usage, int down, int repeat)
{
    struct usb_source *s = lookup(USBP_INPUT_KBD, handle);
    if (!s) return;
    KmKey key = { .src = s->src, .generation = s->generation, .keycode = usage,
                  .down = down, .repeat = repeat };
    int held = input_held_key(s->src, usage);
    if (!input_capture_key(&key))
        input_stop_check(INPUT_ORIGIN_USB, usage, down, repeat || held, 0);
#ifdef KBOOT_USB_KEY_TRACE
    usbp_input_key_trace(handle, usage, down, repeat);
#endif
}

int usb_input_keyboard_available(void)
{
    for (unsigned i = 0; i < 4; ++i)
        if (slots[USBP_INPUT_KBD][i].src) return 1;
    return 0;
}

int usb_input_mouse_available(void)
{
    for (unsigned i = 0; i < 4; ++i)
        if (slots[USBP_INPUT_MOUSE][i].src) return 1;
    return 0;
}

int usbp_input_mouse(u8 handle, i16 dx, i16 dy, u8 buttons)
{
    struct usb_source *s = lookup(USBP_INPUT_MOUSE, handle);
    if (!s) return 0;
    InputEvent e = { .src = s->src, .generation = s->generation, .time_ms = in2_time_ms(),
                     .type = INPUT_EVENT_MOVE, .x = dx, .y = dy };
    if (dx || dy) input_capture(&e);
    e.type = INPUT_EVENT_BUTTON;
    e.x = e.y = 0;
    e.buttons = buttons & 0x1f;
    input_capture(&e);
    return 1;
}

void usbp_input_wheel(u8 handle, i16 delta)
{
    struct usb_source *s = lookup(USBP_INPUT_MOUSE, handle);
    if (!s) return;
    InputEvent e = { .src = s->src, .generation = s->generation, .time_ms = in2_time_ms(),
                     .type = INPUT_EVENT_WHEEL, .x = delta };
    input_capture(&e);
}

int usbp_input_release(int kind, u8 handle)
{
    struct usb_source *s = lookup(kind, handle);
    if (!s) return 0;
    input_src_release(s->src, s->generation);
    *s = (struct usb_source){0};
    if (kind == USBP_INPUT_MOUSE && !usb_input_mouse_available()) {
        i16 x, y;
        mouse_ext_read_legacy(&x, &y);
    }
    usbp_log("USB RELEASE kind=%d src=%u", kind, handle);
    return 1;
}
