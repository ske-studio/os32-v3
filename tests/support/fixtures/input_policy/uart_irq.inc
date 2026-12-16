#include "sys/dev/char/serial.h"
#include "arch_input_interrupt.h"

void uart_fire_irq(unsigned cs, unsigned eflags);
int rshell_active;
static int console_capture, pic_eoi;
static const u8 *uart_data;
static unsigned uart_left;
static uptr uart_abort_jump[5];

int con_sink_capture_active(void) { return console_capture; }

unsigned uart_in(unsigned port)
{
    if (port == SER_CMD) return uart_left ? STS_RXRDY : 0;
    if (port != SER_DATA || !uart_left || pic_eoi || !input_test_irq) __builtin_trap();
    --uart_left;
    return *uart_data++;
}

void uart_out(unsigned port, unsigned value)
{
    if (port == 0 && value == 0x20 && !uart_left && !pic_eoi && input_test_irq)
        pic_eoi = 1;
    else if (port != SER_MASK + 2 || pic_eoi)
        __builtin_trap();
}

void ring3_abort_check(void)
{
    if (!pic_eoi || !input_test_irq) __builtin_trap();
    if (arch_input_child_interrupted(executing, appslots[executing].exec_gen))
        __builtin_longjmp(uart_abort_jump, 1);
}

/* The modeled child makes no terminal or syscall calls before IRQ4 return. */
static int uart_receive(const u8 *bytes, unsigned size, unsigned cs, unsigned eflags)
{
    uart_data = bytes;
    uart_left = size;
    pic_eoi = 0;
    unsigned flags = irq_save();
    int aborted = __builtin_setjmp(uart_abort_jump);
    if (!aborted) uart_fire_irq(cs, eflags);
    irq_restore(flags);
    if (!pic_eoi || uart_left) __builtin_trap();
    return aborted;
}

static int uart_pending(void)
{
    return input_interrupt_pending_for(executing, appslots[executing].exec_gen, 0);
}

static int uart_irq(void)
{
    static const struct InputLegacyProvider provider = {
        .terminal_enabled = terminal_on, .terminal_try = serial_trygetchar,
        .terminal_peek = serial_peekchar,
        .read_cooked = input_read_cooked,
    };
    static const u8 etx[] = {3};
    static const u8 input[] = {'a', 'b', 3};
    const unsigned user_cs = 3, kernel_cs = 0, vm_flag = 1u << 17;
    KbdPolicySnapshot child;
    wait_pending = uart_pending;
    input_legacy_register(&provider);
    rshell_active = 1;
    executing = 3;
    appslots[3].exec_gen = 1;
    if (input_context_owner_register(3, 1, 1, 1) || input_context_owner_select(3, 1) ||
        input_context_snapshot(&child)) return 116;

    kbd_policy_ime_state(1, child.owner, child.command_gen);
    if (uart_receive(input, sizeof input, user_cs, 0) || uart_pending() ||
        fep_read_try(&(int){0}) != IR_RECHECK || input_ime_cancel_take(&child)) return 117;
    ime_cancel_input();

    if (!uart_receive(etx, sizeof etx, user_cs, 0) || uart_pending()) return 116;
    if (input_context_owner_release(3, 1)) return 118;
    appslots[3].exec_gen = 2;
    if (input_context_owner_register(3, 2, 1, 1) || input_context_owner_select(3, 2)) return 118;
    if (input_legacy_try(IL_CHAR) != 'a' || input_legacy_wait(IL_CHAR, 1) != 'b') return 118;
    if (input_legacy_try(IL_CHAR) != -1 || uart_pending()) return 119;

    /* A byte passed under the old context stays a byte in the new context. */
    if (input_context_owner_set(3, 2, INPUT_CONTEXT_RUNNING, 0) ||
        uart_receive(etx, sizeof etx, user_cs, 0) ||
        input_context_owner_set(3, 2, INPUT_CONTEXT_RUNNING, INPUT_CONTEXT_ISIG) ||
        input_legacy_peek(IL_CHAR) != 3 || uart_pending() ||
        input_legacy_try(IL_CHAR) != 3 || uart_pending()) return 120;

    /* Respect a remapped VINTR and defer a kernel-frame request. */
    const u8 remap[] = {'I','K','M','1',2,0,16,0,1,0,0,0,0,0,0,0,
        KBD_POLICY_ROW_TERM,KBD_POLICY_PROFILE_PC98_CUI,INPUT_CONTEXT_RUNNING,0,
        KBD_POLICY_TERM_VINTR,0,0,0,'e',0,0,0,0,0,0,0};
    if (api.kbd_policy_set(remap, sizeof remap) ||
        uart_receive((const u8 *)"e", 1, kernel_cs, 0) || !uart_pending() ||
        !arch_input_child_interrupted(3, 2) || serial_has_data() ||
        api.kbd_policy_reset()) return 121;

    /* A non-user frame (including VM with low CS bits 3) cannot take pending. */
    if (uart_receive(etx, sizeof etx, kernel_cs, 0) || !uart_pending()) return 121;
    guest_active = 1;
    if (uart_receive(etx, sizeof etx, user_cs, vm_flag) || !uart_pending() ||
        !arch_input_child_interrupted(3, 2) || serial_trygetchar() != 3) return 122;
    guest_active = 0;

    serial_gate_set(1);
    if (uart_receive(etx, sizeof etx, user_cs, 0) || uart_pending() ||
        serial_trygetchar() != -1 || serial_gate_get() != 3) return 123;
    serial_gate_set(0);
    kbd_gui_mode = 1;
    if (uart_receive(etx, sizeof etx, user_cs, 0) || serial_trygetchar() != 3) return 123;
    kbd_gui_mode = 0;
    console_capture = 1;
    if (uart_receive(etx, sizeof etx, user_cs, 0) || serial_trygetchar() != 3) return 123;
    console_capture = 0;
    rshell_active = 0;
    if (uart_receive(etx, sizeof etx, user_cs, 0) || serial_trygetchar() != 3) return 123;

    input_legacy_register(0);
    wait_pending = pending;
    executing = 0;
    return input_context_owner_release(3, 2) ? 123 : 0;
}
