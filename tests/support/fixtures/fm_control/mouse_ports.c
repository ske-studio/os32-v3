#include "v86_module.h"
#include "v86_mouse.c"
#include "check.h"

static const struct kdebug_ops debug;
const struct kdebug_ops *v86_debug_ops(void) { return &debug; }
u32 v86_last_gp_cs(void) { return 0; }
u32 v86_last_gp_ip(void) { return 0; }
int v86_kbd_is_port(u16 port) { return 0; }
int v86_pic_is_port(u16 port) { return 0; }
u32 v86_kbd_in(u16 port) { __builtin_trap(); }
u32 v86_pic_in(u16 port) { __builtin_trap(); }
void v86_kbd_out(u16 port, u32 value) { __builtin_trap(); }
void v86_pic_out(u16 port, u32 value) { __builtin_trap(); }
int v86_kbd_pending(void) { __builtin_trap(); }
void v86_pic_keyboard_read(int remaining) { __builtin_trap(); }

static unsigned requests;
void v86_pic_request(u32 irq)
{
    check(irq == 13, "mouse IRQ line");
    ++requests;
}
static void clock_rates(void)
{
    const int rates[] = {100, 60, 30, 15};
    for (int i = 0; i < 4; ++i) {
        v86_mouse_reset();
        requests = 0;
        for (int j = 0; j < 100; ++j) v86_mouse_tick();
        check(!requests, "mouse clock disabled");
        v86_io_out(MOUSE_CTRL, 1, 0);
        v86_io_out(MOUSE_INTERVAL, 1, i);
        for (int j = 1; j <= 100; ++j) {
            v86_mouse_tick();
            check(requests == j * rates[i] / 100, "mouse clock rate");
        }
    }
    v86_mouse_reset();
    v86_mouse_out(MOUSE_CTRL, 0);
    v86_mouse_out(MOUSE_INTERVAL, 1);
    requests = 0;
    v86_mouse_tick();
    v86_mouse_out(MOUSE_CTRL, 0x10);
    v86_mouse_out(MOUSE_CTRL, 0);
    v86_mouse_tick();
    check(!requests, "reset enable phase");
    v86_mouse_out(MOUSE_INTERVAL, 1);
    v86_mouse_tick();
    check(requests == 1, "preserve same rate phase");
    v86_mouse_tick();
    v86_mouse_out(MOUSE_INTERVAL, 2);
    v86_mouse_tick();
    check(requests == 1, "reset rate phase");
}
static void counts(u8 control, int x, int y)
{
    const int expect[] = {x, x >> 4, y, y >> 4};
    for (unsigned i = 0; i < 4; i++) {
        v86_io_out(MOUSE_CTRL, 1, control | (i << 5));
        check((v86_io_in(MOUSE_DATA, 1) & 15) == (expect[i] & 15), "mouse counts");
    }
}

void _start(void)
{
    clock_rates();
    const u16 ports[] = {MOUSE_DATA, MOUSE_DIPSW, MOUSE_CTRL, MOUSE_MODE, MOUSE_INTERVAL};
    v86_mouse_reset();
    check(v86_io_in(MOUSE_CTRL, 1) == 0x1f, "initial INT disable");
    v86_mouse_move(-83, 54);
    counts(0, -83, 54);
    counts(0x80, -83, 54);
    v86_mouse_move(27, -29);
    counts(0x80, -83, 54);
    counts(0, 27, -29);
    counts(0x80, 27, -29);
    counts(0, 0, 0);
    for (unsigned i = 0; i < 3; i++) {
        const u8 expected[] = {0x70, 0xd0, 0xb0};
        v86_mouse_buttons(1u << i);
        check(v86_io_in(MOUSE_DATA, 1) == expected[i], "mouse buttons");
    }
    v86_io_out(MOUSE_MODE, 1, 0x93);
    check(v86_io_in(MOUSE_CTRL, 1) == 15, "mode set");
    v86_mouse_move(10, 0);
    v86_io_out(MOUSE_MODE, 1, 0x7f);
    check(v86_io_in(MOUSE_CTRL, 1) == 0x8f, "BSR set");
    v86_mouse_buttons(0);
    check(v86_io_in(MOUSE_DATA, 1) == 0xfa, "BSR latch");
    v86_io_out(MOUSE_MODE, 1, 7);
    v86_io_out(MOUSE_MODE, 1, 0x92);
    check(v86_io_in(MOUSE_CTRL, 1) == 15, "any mode set");
    v86_io_out(MOUSE_MODE, 1, 14);
    check(v86_io_in(MOUSE_DATA, 1) == 0xf0, "BSR clear");
    for (unsigned i = 0; i < 5; i++) {
        v86_io_out(MOUSE_CTRL, 1, 0x1f);
        v86_io_out(MOUSE_INTERVAL, 1, 2);
        check(v86_io_in(ports[i], 2) == 0xffff, "mouse word read");
        v86_io_out(ports[i], 2, ports[i] == MOUSE_MODE ? 0x93 : 0);
        check(v86_io_in(MOUSE_CTRL, 1) == 0x1f && mouse.interval == 2, "mouse word write");
        if (ports[i] != MOUSE_CTRL && ports[i] != MOUSE_DATA)
            check(v86_io_in(ports[i], 1) == 0xff, "fixed input");
    }
    v86_io_out(MOUSE_DATA, 1, 0);
    v86_io_out(MOUSE_DIPSW, 1, 0);
    check(v86_io_in(MOUSE_DATA, 1) == 0xf0 && v86_io_in(MOUSE_CTRL, 1) == 0x1f, "ignored output");
    for (int i = 0; i < 4; i++) {
        v86_io_out(MOUSE_INTERVAL, 1, i);
        v86_io_out(MOUSE_INTERVAL, 1, i + 4);
        check(mouse.interval == i, "mouse interval");
    }
    const int motions[] = {-129, -128, 127, 128};
    const int clipped[] = {-128, -128, 127, 127};
    for (unsigned i = 0; i < 4; i++) {
        v86_mouse_reset();
        v86_mouse_move(motions[i], 17);
        counts(0, motions[i], 17);
        counts(0x80, clipped[i], 17);
        counts(0, 0, 0);
        v86_mouse_move(motions[i], 17);
        int reverse = motions[i] < 0 ? 1 : -1;
        v86_mouse_move(reverse, 0);
        counts(0, motions[i] + reverse, 17);
    }
    v86_mouse_reset();
    v86_mouse_move(32767, -32768);
    v86_mouse_move(1, -1);
    counts(0, 0x00, 0xff);
    counts(0x80, -128, 127);

    v86_mouse_reset();
    v86_mouse_move(15, 0);
    check((v86_io_in(MOUSE_DATA, 1) & 15) == 15, "live low before move");
    v86_mouse_move(1, 0);
    v86_io_out(MOUSE_CTRL, 1, 0x20);
    check((v86_io_in(MOUSE_DATA, 1) & 15) == 1, "live high after move");
    passed();
}
