#include "mouse.h"
#include "pc98.h"
#include "io.h"
#include "../../../hal/input/in2_int.h"

static u8 bus_hal_src;
static u16 bus_hal_generation;

void mouse_hal_init(void)
{
    int src = input_src_register(INPUT_KIND_MOUSE, INPUT_ORIGIN_NATIVE,
                                 &bus_hal_generation);
    bus_hal_src = src > 0 ? (u8)src : 0;
}

static void capture(u8 src, u16 generation, i8 dx, i8 dy, u8 raw)
{
    if (!src) return;
    InputEvent e = { .src = src, .generation = generation,
                     .time_ms = in2_time_ms(), .type = INPUT_EVENT_MOVE,
                     .x = dx, .y = dy };
    if (dx || dy) input_capture(&e);
    e.type = INPUT_EVENT_BUTTON; e.x = e.y = 0;
    if (!(raw & MOUSE_LEFT)) e.buttons |= MOUSE_BTN_LEFT;
    if (!(raw & MOUSE_RIGHT)) e.buttons |= MOUSE_BTN_RIGHT;
    if (!(raw & MOUSE_MIDDLE)) e.buttons |= MOUSE_BTN_MIDDLE;
    input_capture(&e);
}

void mouse_hal_capture(i8 dx, i8 dy, u8 raw)
{
    capture(bus_hal_src, bus_hal_generation, dx, dy, raw);
}

static u8 seamless_hal_src;
static u16 seamless_hal_generation;

void mouse_hal_seamless_init(void)
{
    if (seamless_hal_src) return;
    int src = input_src_register(INPUT_KIND_MOUSE, INPUT_ORIGIN_NATIVE,
                                 &seamless_hal_generation);
    seamless_hal_src = src > 0 ? (u8)src : 0;
}

/* One absolute sample per foreground snapshot. */
void mouse_hal_seamless_poll(void)
{
    i16 x, y;
    if (seamless_hal_src) {
        u32 time_ms = in2_time_ms();
        int sampled = seamless_mouse_poll(&x, &y);
        u8 buttons = mouse_read_buttons();
        unsigned f = irq_save();
        if (sampled)
            mouse_ext_sample(seamless_hal_src, seamless_hal_generation, x, y, time_ms);
        InputEvent e = { .src = seamless_hal_src, .generation = seamless_hal_generation,
                         .time_ms = time_ms, .type = INPUT_EVENT_BUTTON,
                         .buttons = buttons };
        input_capture(&e);
        irq_restore(f);
    }
}

/* シームレスで起動した機械のゲスト (V86) の間: NP21/W が模擬するバスマウスの相対の
 * 移動量を jiffy ごとに読む。IRQ13 は禁止のまま。motion=0 は溜まった分を捨てる。 */
void mouse_hal_guest_poll(int motion)
{
    i8 dx, dy;
    u8 raw = bus_mouse_read(BUS_MOUSE_INT_OFF, &dx, &dy);
    unsigned f = irq_save();
    if (!motion) dx = dy = 0;
    capture(seamless_hal_src, seamless_hal_generation, dx, dy, raw);
    irq_restore(f);
}
