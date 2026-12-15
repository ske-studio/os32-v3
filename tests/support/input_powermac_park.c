/* 期待の出所: PC-98 の kbd_legacy_provider と同じ意味 (POLICY_DEV §10、今の PC-98 の振る舞い) */
#include "input_boot.h"
#include "input_usb.h"
#include "input_service.h"
#include "in2_int.h"
#include "kbd_contract.h"
#include "kbd_inject.h"
#include "clock_source.h"
#include "exec.h"
#include "idle_work.h"
#include "con_sink.h"

volatile int kbd_gui_mode;
volatile u32 tick_count;
static int injected, waits, polls, steps;
static u32 now_us, tick;

int platform_clock_read_us(u32 *lo, u32 *hi)
{
    *lo = now_us;
    *hi = 1;
    return 0;
}
int exec_park_kbd(void) { waits++; return 0; }
int exec_park_poll(u32 now_tick) { polls++; tick = now_tick; return 0; }
/* A refused park falls through to idle. Supply Esc even if the hook is missing. */
void idle_wait_step(void) { steps++; injected = 1; }
int kbd_inject_peek(u8 *out)
{
    if (!injected) return 0;
    *out = 0x1b;
    return 1;
}
int kbd_inject_take(u8 *out)
{
    int found = kbd_inject_peek(out);
    injected = 0;
    return found;
}
void kbd_set_gui_mode(int on) { kbd_gui_mode = on; }
int con_sink_capture_active(void) { return 0; }
int ring3_wait_pending(void) { return 0; }
void pm_input_usb_note_remote(void) {}
int pm_input_usb_take(void) { return 37; }
int pm_input_usb_peek(void) { return 37; }
u32 pm_input_usb_dropped(void) { return 0; }
u8 platform_fep_key_shift(void) { return 0; }
void kbd_discard_stop(void) {}
int legacy_raw_take(void) { return -1; }
int input_key_pressed(u8 sc) { return 0; }
u8 input_key_mods(void) { return 0; }

int main(void)
{
    pm_input_boot();
    if (input_getkey_kapi() != 37 || input_trygetkey() != 37 || waits || polls) return 4;
    input_set_gui_mode(1);
    if (input_getkey_kapi() != 0x1b || waits != 1 || steps != 1 || polls) return 1;
    if (input_peekkey() != -1 || input_trygetchar_local() != -1 || polls) return 5;
    now_us = 19999;
    tick_count = 1;
    if (input_trygetkey() != -1 || polls != 1) return 2;
    if (tick != 1) return 3;
    now_us = 20000;
    tick_count = 2;
    if (input_trygetchar() != -1 || polls != 2 || tick != 2) return 6;
    injected = 1;
    if (input_trygetkey() != 0x1b || polls != 2 || waits != 1) return 7;
    return 0;
}
