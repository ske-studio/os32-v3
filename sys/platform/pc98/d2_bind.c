/* PC-9821 resident input wiring. Registration performs no device I/O. */
#include "input_service.h"
#include "clock_service.h"
#include "cpu_calibrate.h"
#include "../../dev/char/rtc.h"
#include "port_service.h"
#include "console_output.h"
#include "../../dev/char/serial.h"
#include "serial_kapi.h"
#include "pointer_service.h"
#include "input/mouse.h"
#include "input/kbd.h"

static int pc98_cpu_measured(void) { return !cpu_calibrate_used_fallback(); }
static const ClockOps pc98_clock = {
    .read_date = rtc_read_date, .write_date = rtc_write_date,
    .cpu_measured = pc98_cpu_measured,
};

static u8 pc98_shift_state(void) { return kbd_shift_state; }
static const InputOps pc98_input = {
    .irq = KBD_IRQ,
    .getchar = kbd_getchar,
    .getkey = kbd_getkey,
    .trygetchar = kbd_trygetchar,
    .trygetkey = kbd_trygetkey,
    .peekkey = kbd_peekkey,
    .trygetchar_local = kbd_trygetchar_local,
    .getchar_kapi = kbd_getchar_kapi,
    .getkey_kapi = kbd_getkey_kapi,
    .getkey_wait = kbd_getkey_wait,
    .has_key = kbd_has_key,
    .is_pressed = kbd_is_pressed,
    .trygetrawkey = kbd_trygetrawkey,
    .modifiers = kbd_get_modifiers,
    .dropped_count = kbd_dropped_count,
    .shift_state = pc98_shift_state,
    .gui_mode = kbd_set_gui_mode,
    .discard_stop = kbd_discard_stop,
    .diag = kbd_diag,
    .diag_log = kbd_diag_log,
};

static const PointerOps pc98_pointer = {
    .poll = mouse_poll,
    .available = mouse_available,
    .bounds = mouse_set_bounds,
    .cursor_mode = mouse_cursor_set_mode,
    .cursor_show = mouse_cursor_show,
    .cursor_hide = mouse_cursor_hide,
};

/* serial.h is part of the HWDEV contract. Keep the legacy entry as a
 * forwarding symbol so the module contract CRC stays stable. */
void serial_puts_kapi(const char *str) { port_puts_kapi(str); }

static void pc98_port_init(u32 baud) { serial_init((unsigned long)baud); }
static int pc98_port_init_vfast(u32 baud) { return serial_init_vfast((unsigned long)baud); }
static const PortOps pc98_port = {
    .init = pc98_port_init, .putchar = serial_putchar,
    .puts_pace = serial_puts_pace,
    .getchar_kapi = serial_getchar_kapi, .putchar_kapi = serial_putchar_kapi,
    .trygetchar = serial_trygetchar, .is_initialized = serial_is_initialized,
    .init_vfast = pc98_port_init_vfast, .get_status = serial_get_status,
    .diag = serial_diag_get,
    .puts = serial_puts,
    .gate_set = serial_gate_set,
    .gate_put = serial_gate_put,
    .gate_get = serial_gate_get,
    .hold_take = serial_hold_take,
    .hold_dropped = serial_hold_dropped,
};
static const ConOutputOps pc98_console_output = { .putchar = serial_putchar };
const EmergencyOps emergency_output = {
    .puts_polled = pc98_serial_puts_polled, .gate_active = pc98_serial_gate_active,
};

void pc98_d2_bind(void)
{
    input_register(&pc98_input);
    mouse_pointer_backend_register(&pc98_mouse_backend);
    pointer_register(&pc98_pointer);
    port_register(&pc98_port);
    clock_register(&pc98_clock);
    con_output_register(&pc98_console_output);
}
