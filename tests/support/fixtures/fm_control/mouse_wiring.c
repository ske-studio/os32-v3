#include "sys/platform/pc98/input/mouse.c"
#include "sys/platform/pc98/input/mouse_bus.c"
#include "check.h"

struct v86_session_state v86_session;
static int writes, reads, captures, irq_masked, baseline, polls;
static unsigned mode, interval, control;
static int np2;
int np2_detect(void) { return np2; }
int seamless_mouse_init(void) { return np2; }
void mouse_hal_seamless_init(void) {}
void mouse_hal_init(void) {}
void mouse_pointer_init_position(void) {}
void mouse_ext_mode(int enabled) {}
void kprintf(u8 attr, const char *fmt, ...) {}

void outp(unsigned port, unsigned value)
{
    ++writes;
    if (port == MOUSE_MODE) mode = value;
    if (port == MOUSE_INTERVAL) interval = value;
    if (port == MOUSE_CTRL) control = value;
}
unsigned inp(unsigned port) { ++reads; return 0; }
void irq_enable(unsigned irq) { check(irq == 13, "physical IRQ"); irq_masked = 0; }
void irq_disable(unsigned irq) { check(irq == 13, "physical IRQ"); irq_masked = 1; }
void pointer_absolute_reset(void) { ++baseline; }
void mouse_hal_capture(i8 dx, i8 dy, u8 raw) { ++captures; }
void mouse_hal_seamless_poll(void) { ++polls; }
int legacy_active(void) { return 0; }
void mouse_legacy_snapshot(i16 *dx, i16 *dy, u8 *buttons, i16 *x, i16 *y) {}

void _start(void)
{
    for (unsigned seamless = 0; seamless <= 1; ++seamless) {
        np2 = seamless;
        irq_masked = 1;
        mode = interval = control = 0xff;
        mouse_init();
        check(mode == 0x93 && !interval && control == (seamless ? 0x10 : 0), "initial 8255");
        check(irq_masked == seamless, "initial physical IRQ");
        mouse_guest_begin();
        v86_session.mouse_started = 1;
        check(!irq_masked, "guest IRQ unmasked");
        writes = reads = captures = 0;
        mouse_irq_handler();
        check(!writes && !reads && !captures, "guest counters untouched");
        mouse_pointer_snapshot(0, 0, 0, 0, 0);
        check(!polls, "guest seamless suspended");
        mode = interval = control = 0xff;
        mouse_guest_end();
        v86_session.mouse_started = 0;
        check(mode == 0x93 && !interval && control == (seamless ? 0x10 : 0), "host 8255 restored");
        check(irq_masked == seamless && baseline == seamless, "host mouse restored");
        if (!seamless) {
            mouse_irq_handler();
            check(captures == 1 && reads == 4, "host IRQ latch");
        }
    }
    mouse_pointer_snapshot(0, 0, 0, 0, 0);
    check(polls == 1, "host seamless resumed");
    passed();
}
