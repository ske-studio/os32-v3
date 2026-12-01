/* Drive the byte delivery used by IRQ1 and its resident-shell abort target.
 * Hardware reads and the pressed-key state are supplied by the fixture. */
#include "sys/platform/pc98/input/kbd.c"
#include "sys/kern/exec/exec.c"
#include "sys/input/input_interrupt.c"

unsigned input_test_irq;
volatile u32 tick_count;
volatile int kbd_gui_mode, kbd_stop_suppressed;
volatile u32 kctx_irq_depth, kctx_exc_depth;
static int ctrl, graphics;
static inline int _irq_enabled(void) { return !input_test_irq; }

void kbd_hal_capture(u8 sc)
{
    if ((sc & SCANCODE_KEY) == KEY_CTRL) ctrl = !(sc & SCANCODE_BREAK);
}
int input_key_pressed(u8 sc) { return sc == KEY_CTRL && ctrl; }
int legacy_active(void) { return 0; }
int legacy_kbd_push(u8 sc) { __builtin_trap(); }
int legacy_consume_stop(void) { return 0; }
void legacy_request_exit(void) { __builtin_trap(); }
int appslot_cur(void) { return APP_ID_SHELL; }
int con_sink_is_enabled(void) { return 0; }
int appslot_gfx_resource_snapshot(int owner, u32 *gen)
{
    if (!graphics || owner != APP_ID_SHELL) return -1;
    *gen = 1;
    return 0;
}
int appslot_gfx_owner_exit_if(int owner, u32 gen)
{
    if (kctx_irq_depth || input_test_irq || owner != APP_ID_SHELL || gen != 1) __builtin_trap();
    graphics = 0;
    return 1;
}
int finish_display(void)
{
    exec_cui_display_abort();
    return graphics ? -1 : 0;
}
int appslot_abort_admit(int gui, u32 now) { __builtin_trap(); }
void appslot_stop_request(void) { __builtin_trap(); }
int appslot_abort_request(void) { __builtin_trap(); }

void physical_stop(void)
{
    graphics = 1;
    ++kctx_irq_depth;
    kbd_deliver(KEY_CTRL);
    kbd_deliver(KEY_STOP);
    kbd_deliver(KEY_STOP | SCANCODE_BREAK);
    kbd_deliver(KEY_CTRL | SCANCODE_BREAK);
    --kctx_irq_depth;
    if (!graphics) __builtin_trap();
}

#include "sys/hal/input/legacy_ring.c"
#include "sys/input/input_context.c"
#include "sys/input/input_delivery.c"

void input_work_invalidate_locked(void) {}
const struct InputLegacyProvider *input_legacy_provider(void) { return 0; }
AppSlot *appslot_get(int owner)
{
    static AppSlot shell = {.exec_gen = 1};
    return owner == APP_ID_SHELL ? &shell : 0;
}

int start_input(void)
{
    input_interrupt_init();
    return input_context_first_shell(1);
}
int begin_command(void) { return input_context_owner_begin(APP_ID_SHELL, 1); }
int end_command(void)
{
    return input_context_owner_end(APP_ID_SHELL, 1) || finish_display();
}
int set_delivery(u32 mode) { return input_context_delivery_set(APP_ID_SHELL, 1, mode); }
void interrupt_listing(void)
{
    KbdPolicySnapshot dst;
    if (input_context_snapshot(&dst) || input_interrupt_capture(&dst, KBD_POLICY_ACTION_INTERRUPT))
        __builtin_trap();
}
int take_listing(void)
{
    KbdPolicySnapshot dst;
    u32 reason;
    return !input_context_snapshot(&dst) && !input_interrupt_take(&dst, &reason);
}
