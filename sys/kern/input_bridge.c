#include "input_service.h"
#include "kbd_contract.h"
#include "kbd_inject.h"
#include "console.h"
#include "con_sink.h"
#include "gfx_lifecycle.h"
#include "exec_wait_contract.h"
#include "kprintf.h"
#include "sys/hal/input/in2_int.h"
#include "sys/hal/input/input_work.h"
#include "sys/input/input_policy.h"
#include "sys/input/input_context.h"

static const InputOps *dev;

void input_register(const InputOps *ops) { dev = ops; }
u32 input_irq(void) { return dev ? dev->irq : 0; }
int input_diag(KbdDiag *out) { return dev ? dev->diag(out) : OS32_ERR_NOSYS; }
int input_diag_log(u32 seq, KbdDiagLogEnt *out, int max)
{
    return dev ? dev->diag_log(seq, out, max) : OS32_ERR_NOSYS;
}

int input_terminal_enabled(void)
{
    return dev && rshell_active && !con_sink_capture_active();
}
static int term_try(void) { return dev->terminal_try(); }
static int term_peek(void) { return dev->terminal_peek(); }
static int gui_on(void) { return kbd_gui_mode; }
static int inject_try(void)
{
    u8 b;
    return kbd_inject_take(&b) ? b : -1;
}
static int inject_peek(void)
{
    u8 b;
    return kbd_inject_peek(&b) ? b : -1;
}
static void fg_poll(void)
{
    if (!kbd_gui_mode) gfx_foreground_poll();
}
static u32 timeout_ms(void) { return KBD_RSHELL_TIMEOUT_SEC * 1000; }

static const struct InputLegacyProvider bridge = {
#if OS32_HOOK_IME
    .capture_ime = input_capture_ime, .flush_actions = input_ime_action_flush,
    .read_cooked = input_read_cooked,
#endif
    .terminal_try = term_try, .terminal_peek = term_peek,
    .terminal_enabled = input_terminal_enabled,
    .inject_try = inject_try, .inject_peek = inject_peek, .gui_active = gui_on,
    .try_key = legacy_cooked_take, .peek_key = legacy_cooked_peek,
    .wait_prepare = fg_poll, .wait_ticks = in2_time_ms, .wait_timeout_ticks = timeout_ms,
};

int input_bridge_boot(u8 machine, const KmBackend *native)
{
    int rc = native ? km_backend_register(native) : 0;
    if (!rc) rc = km_backend_register(&hid_jp_backend);
    if (!rc) rc = ikm_policy_init(machine, native, &hid_jp_backend, input_policy_pressed);
    if (rc) kprintf(KLOG_LEGACY_RED, "[kbd] keymap registration failed (%d)\n", rc);
    int work = input_work_register();
    if (work < 0) kprintf(KLOG_ATTR, "USB repeat uses synchronous delivery (%d)\n", work);
    input_legacy_register(&bridge);
    return rc;
}

int input_getkey(void) { return input_legacy_wait(IL_KEY, 0); }
int input_getkey_wait(int interruptible) { return input_legacy_wait(IL_KEY, interruptible); }
int input_trygetchar(void) { fg_poll(); return input_legacy_try(IL_CHAR); }
int input_trygetkey(void) { fg_poll(); return input_legacy_try(IL_KEY); }
int input_trygetchar_local(void) { return input_legacy_try(IL_LOCAL_CHAR); }
int input_peekkey(void) { return input_legacy_peek(IL_KEY); }
int input_getchar_kapi(void)
{
    int c = input_legacy_wait(IL_CHAR, 1);
    if (c < 0) ring3_abort_check();
    return c;
}
int input_getkey_kapi(void)
{
    int c = input_legacy_wait(IL_KEY, 1);
    if (c < 0) ring3_abort_check();
    return c;
}

u8 input_shift_state(void) { return legacy_cooked_taken_mods(); }
u32 input_get_modifiers(void) { return kbd_shift_state; }
int input_is_pressed(int scancode)
{
    return (unsigned)scancode <= SCANCODE_KEY && input_key_pressed((u8)scancode);
}
int input_trygetrawkey(void) { return legacy_raw_take(); }
u32 input_dropped_count(void) { return legacy_cooked_dropped() + legacy_raw_dropped(); }
void input_set_gui_mode(int on) { kbd_set_gui_mode(on); }
void input_discard_stop(void) { kbd_discard_stop(); }
