/* 期待の出所: 両機種の共通の打鍵処理 (POLICY_DEV §10) */
#include "fixtures/fail.h"
#include "keymap.h"
#include "sys/input/input_context.h"
#include "sys/input/input_policy.h"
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
int legacy_cooked_take(void) { return 37; }
int legacy_cooked_peek(void) { return 37; }
int rshell_active;
void gfx_foreground_poll(void) {}
void ring3_abort_check(void) {}
u32 in2_time_ms(void) { return now_us / 1000; }
int input_work_register(void) { return 0; }
int km_backend_register(const KmBackend *map) { return 0; }
int ikm_policy_init(u8 machine, const KmBackend *native, const KmBackend *hid, int (*pressed)(void)) { return 0; }
void kprintf(u8 color, const char *fmt, ...) {}
void kbd_discard_stop(void) {}
int legacy_raw_take(void) { return -1; }
static int published, applied, gui_keys;
static u32 last_action;
static const KbdPolicySnapshot foreground = {.owner = 1, .exec_gen = 2, .command_gen = 3};

int legacy_active(void) { return 0; }
int fep_services_public(void) { return published; }
int input_context_snapshot(KbdPolicySnapshot *out) { *out = foreground; return 0; }
u32 legacy_cooked_pushed(void) { return 0; }
u32 legacy_cooked_popped(void) { return 0; }
int ime_apply_absolute(u32 action) { last_action = action; applied++; return 0; }
void input_emit_keymap(const KmEvalResult *result, u8 down, u8 raw, u8 mods, u8 consumed)
{
    if (down) gui_keys++;
}

static int capture(u8 usage, u8 mods, u8 held)
{
    KmKey key = {.src = 1, .keycode = usage, .down = 1};
    KmState state = {.mods = mods};
    KmEvalResult result;
    FAIL_IF(km_eval(&hid_jp_backend, usage, &state, &result), "hid-eval");
    return input_capture_delivery(&key, held, &result, 1, 0);
}

static void check_ime(void)
{
    FAIL_IF(!capture(0x90, 0, 0) || input_trygetkey() != 37 || applied, "ime-unpublished");
    published = 1;
    FAIL_IF(!capture(0x90, 0, 0) || input_trygetkey() != 37 ||
            applied != 1 || last_action != INPUT_IME_ON, "kana-on");
    FAIL_IF(!capture(0x90, 0, 1) || input_trygetkey() != 37 || applied != 1, "kana-held");
    FAIL_IF(!capture(0x91, 0, 0) || input_trygetkey() != 37 ||
            applied != 2 || last_action != INPUT_IME_OFF, "eisu-off");
    /* A zero return is the path to terminal interrupt handling. */
    FAIL_IF(capture(6, KM_MOD_CTRL, 0) || input_ime_cancel_pending(), "ctrl-c-pass");
    kbd_policy_ime_state(1, foreground.owner, foreground.command_gen);
    FAIL_IF(!capture(6, KM_MOD_CTRL, 0) || input_ime_cancel_take(&foreground) ||
            input_ime_cancel_pending(), "ctrl-c-compose");
    kbd_policy_ime_state(0, 0, 0);
}

int main(void)
{
    input_bridge_boot(IKM_PLATFORM_MAC, 0);
    if (input_getkey_kapi() != 37 || input_trygetkey() != 37 || waits || polls) return 4;
    check_ime();
    FAIL_IF(input_legacy_provider()->flush_actions != input_ime_action_flush, "flush-actions");
    input_set_gui_mode(1);
    FAIL_IF(!capture(0x90, 0, 0) || gui_keys != 1 || input_ime_action_due(0), "gui-kana");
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
