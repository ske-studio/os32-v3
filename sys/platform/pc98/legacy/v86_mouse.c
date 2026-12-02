#include "v86_mouse.h"
#include "pc98.h"
#include "v86_pic.h"
#include "pointer_service.h"

enum { IRQ_DISABLE = 0x10, HIGH_NIBBLE = 0x20, Y_AXIS = 0x40, HC = 0x80 };

static struct mouse_state {
    i8 live[2], held[2];
    u8 buttons, control, interval, phase;
} mouse;

void v86_mouse_reset(void)
{
    mouse = (struct mouse_state){ .control = IRQ_DISABLE };
}

static i8 accumulate(i8 current, i16 delta)
{
    int sum = current + delta;
    if (sum < -128) return -128;
    if (sum > 127) return 127;
    return (i8)sum;
}

void v86_mouse_move(i16 dx, i16 dy)
{
    mouse.live[0] = accumulate(mouse.live[0], dx);
    mouse.live[1] = accumulate(mouse.live[1], dy);
}

void v86_mouse_buttons(u8 mask)
{
    mouse.buttons = mask;
}

void v86_mouse_tick(void)
{
    static const u8 rate[] = {100, 60, 30, 15};
    if (mouse.control & IRQ_DISABLE) return;
    mouse.phase += rate[mouse.interval];
    if (mouse.phase >= 100) {
        mouse.phase -= 100;
        v86_pic_request(13);
    }
}

int v86_mouse_is_port(u16 port)
{
    return port == MOUSE_DATA || port == MOUSE_DIPSW || port == MOUSE_CTRL ||
           port == MOUSE_MODE || port == MOUSE_INTERVAL;
}

u8 v86_mouse_in(u16 port)
{
    if (port == MOUSE_CTRL) return mouse.control | 0x0f;
    if (port != MOUSE_DATA) return 0xff;

    const i8 *axes = mouse.control & HC ? mouse.held : mouse.live;
    u8 count = (u8)axes[!!(mouse.control & Y_AXIS)];
    u8 data = 0xf0;
    if (mouse.buttons & MOUSE_BTN_LEFT) data &= ~MOUSE_LEFT;
    if (mouse.buttons & MOUSE_BTN_MIDDLE) data &= ~MOUSE_MIDDLE;
    if (mouse.buttons & MOUSE_BTN_RIGHT) data &= ~MOUSE_RIGHT;
    if (mouse.control & HIGH_NIBBLE) count >>= 4;
    return data | (count & 0x0f);
}

static void set_control(u8 next)
{
    if ((next & HC) && !(mouse.control & HC)) {
        for (int axis = 0; axis < 2; axis++) {
            mouse.held[axis] = mouse.live[axis];
            mouse.live[axis] = 0;
        }
    }
    if ((next ^ mouse.control) & IRQ_DISABLE) mouse.phase = 0;
    mouse.control = next & 0xf0;
}

void v86_mouse_out(u16 port, u8 value)
{
    if (port == MOUSE_CTRL) {
        set_control(value);
    } else if (port == MOUSE_MODE) {
        if (value == MOUSE_8255_MODE_INPUT) {
            set_control(0);
        } else if (!(value & 0x80)) {
            u8 bit = 1u << ((value >> 1) & 7);
            if (bit >= 0x10)
                set_control(value & 1 ? mouse.control | bit : mouse.control & ~bit);
        }
    } else if (port == MOUSE_INTERVAL && value <= 3 && value != mouse.interval) {
        mouse.interval = value;
        mouse.phase = 0;
    }
}
