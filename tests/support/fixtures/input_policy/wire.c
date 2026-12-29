#include "input_service.h"
#include "input_policy.h"
#include "../fail.h"
#include "os32_kapi_shared.h"
#include "policy_table.h"
#include "appslot.h"
#include "io.h"
#include "in2_int.h"
#include "kbd_contract.h"
#include "kbd_inject.h"
#include "con_sink.h"
#include "launch.h"
#ifndef __PPC__
#include "sys/platform/pc98/input/kbd.h"
#endif

unsigned input_test_irq;
void gfx_foreground_poll(void) {}
static int exclusive, caller = 1, user, deny_read;
static KernelAPI api;
static uptr fault_jump[5];
static u32 read_len, denied_write_addr;
static struct { u32 addr, len; } write_ranges[2];

int ring3_user_range_ok(u32 ptr, u32 len)
{
    (void)ptr;
    read_len = len;
    return !user || !deny_read;
}

int ring3_user_ranges_writable(u32 a, u32 la, u32 b, u32 lb)
{
    write_ranges[0].addr = a;
    write_ranges[0].len = la;
    write_ranges[1].addr = b;
    write_ranges[1].len = lb;
    return !user || ((!la || a != denied_write_addr) &&
                     (!lb || b != denied_write_addr));
}

void ring3_fault_kill(void)
{
    __builtin_longjmp(fault_jump, 1);
}

static AppSlot appslots[APP_SLOT_COUNT];
int appslot_gfx_resource_snapshot(int owner, u32 *gen) { return -1; }
static int executing;
int appslot_cur(void) { return executing ? executing : caller; }
int res_owner_get(void) { return caller; }
AppSlot *appslot_get(int id) { return id == 1 || id == 2 ? &appslots[id] : 0; }
volatile int ring3_wm_depth;
static int pump_busy;
int ring3_gui_pump_busy(void) { return pump_busy; }
static int handler_owner;
int gui_registered(void) { return 1; }
int appslot_present_owner(void) { return handler_owner ? handler_owner : caller; }
int ring3_call_from_user(void) { return user; }
int __wrap_input_display_restore_drain(void) { return 0; }
int __wrap_input_display_restore_lock(unsigned *flags) { *flags = irq_save(); return 0; }
static void discard(void) {}

int in2_excl_keyboard(void) { return exclusive; }
static unsigned diagnostics;
void kprintf(u8 attr, const char *fmt, ...) { (void)attr; (void)fmt; ++diagnostics; }
#ifdef FAIL_INIT
int legacy_shell_dispatch(void);
int write_gui_raw(const int *raw);
int __wrap_ikm_policy_init(u8 platform, const KmBackend *pc98, const KmBackend *hid,
                           int (*pressed)(void))
{
    (void)platform; (void)pc98; (void)hid; (void)pressed;
    return OS32_ERR_INVAL;
}
#endif
volatile u32 tick_count;
void appslot_poll_yield_reset(void) {}
static int guest_active;
int legacy_active(void) { return guest_active; }
u32 in2_time_ms(void) { return tick_count; }
void input_emit_in2(const InputEvent *e) { (void)e; }
int in2_excl_drop_raw(u8 sc, int is_break) { (void)sc; (void)is_break; return 0; }

#ifdef __PPC__
#include "usb_platform.h"
int input_src_info(u8 src, u16 gen, u8 *kind, u8 *origin)
{ *kind = INPUT_KIND_KBD; *origin = INPUT_ORIGIN_USB; return src == 1 && gen == 1; }
#else
#include "sys/hal/input/in2_int.h"
int input_src_register(u8 kind, u8 origin, u16 *gen)
{ (void)kind; (void)origin; *gen = 1; return 1; }
void input_src_release(u8 src, u16 gen) { (void)src; (void)gen; }
int input_src_info(u8 src, u16 gen, u8 *kind, u8 *origin)
{
    *kind = INPUT_KIND_KBD;
    *origin = src == 2 ? INPUT_ORIGIN_USB : INPUT_ORIGIN_NATIVE;
    return (src == 1 || src == 2) && gen == 1;
}
#endif

static int check_unavailable(u8 *base, unsigned size)
{
    u8 readback[32];
    u32 needed;
    KbdPolicyAction out;
    KbdPolicyKey key_out;
    if (api.kbd_policy_set(base, size) != OS32_ERR_NOSYS ||
        api.kbd_policy_get(readback, size, &needed) != OS32_ERR_NOSYS ||
        api.kbd_policy_reset() != OS32_ERR_NOSYS ||
        api.kbd_policy_context_set(INPUT_CONTEXT_RUNNING, INPUT_CONTEXT_ISIG) != OS32_ERR_NOSYS ||
        api.kbd_policy_command_begin() != OS32_ERR_NOSYS || api.kbd_policy_command_end() != OS32_ERR_NOSYS ||
        api.kbd_policy_delivery_set(0) != OS32_ERR_NOSYS ||
        api.kbd_policy_action_read(&out, 1) != OS32_ERR_NOSYS ||
        api.kbd_policy_key_read(&key_out, 1) != OS32_ERR_NOSYS) return 2;
    return 0;
}

static int check_guards(void)
{
    union { u32 needed; u8 bytes[32]; } buffer = {0};
    KbdPolicyAction action = {0};
    KbdPolicyKey key = {0};
    u32 needed = 0;
    user = 1;
    deny_read = 1;
    denied_write_addr = (u32)&action;
    read_len = write_ranges[0].len = 0;
    if (__builtin_setjmp(fault_jump)) return 1;
    if (api.kbd_policy_set(buffer.bytes, 17) != OS32_ERR_INVAL ||
        api.kbd_policy_set((void *)0xfffffff1UL, 16) != OS32_ERR_INVAL ||
        api.kbd_policy_get(buffer.bytes + 1, 16, &buffer.needed) != OS32_ERR_INVAL ||
        api.kbd_policy_get(buffer.bytes, 16, (u32 *)(buffer.bytes + 1)) != OS32_ERR_INVAL ||
        api.kbd_policy_get((void *)0xfffffff1UL, 16, &needed) != OS32_ERR_INVAL ||
        api.kbd_policy_action_read(NULL, 1) != OS32_ERR_INVAL ||
        api.kbd_policy_action_read((void *)0xfffffff4UL, 1) != OS32_ERR_INVAL ||
        api.kbd_policy_key_read(&key, KBD_POLICY_READ_MAX + 1) != OS32_ERR_INVAL ||
        read_len || write_ranges[0].len) return 1;
    if (!__builtin_setjmp(fault_jump)) {
        api.kbd_policy_set(buffer.bytes, sizeof buffer);
        return 1;
    }
    if (read_len != sizeof buffer) return 1;
    if (!__builtin_setjmp(fault_jump)) {
        api.kbd_policy_action_read(&action, 1);
        return 1;
    }
    if (write_ranges[0].addr != (u32)&action ||
        write_ranges[0].len != sizeof action) return 1;
    deny_read = 0;
    denied_write_addr = 0;
    if (api.kbd_policy_action_read((void *)1, 0) != OS32_ERR_NOSYS ||
        api.kbd_policy_key_read(NULL, 0) != OS32_ERR_NOSYS) return 1;
    user = 0;
    return api.kbd_policy_set(buffer.bytes, sizeof buffer) != OS32_ERR_NOSYS;
}

static int check_get_fault(int deny_wire)
{
    /* Static outputs retain their values across the simulated fault. */
    static u32 needed;
    static u8 wire[32];
    needed = 0x5a5a5a5a;
    for (unsigned i = 0; i < sizeof wire; ++i)
        wire[i] = 0x5a;
    user = 1;
    denied_write_addr = deny_wire ? (u32)wire : (u32)&needed;
    write_ranges[0].len = write_ranges[1].len = 0;
    if (!__builtin_setjmp(fault_jump)) {
        api.kbd_policy_get(wire, sizeof wire, &needed);
        return 1;
    }
    user = 0;
    denied_write_addr = 0;
    if (write_ranges[0].addr != (u32)&needed || write_ranges[0].len != sizeof needed ||
        write_ranges[1].addr != (u32)wire || write_ranges[1].len != sizeof wire ||
        needed != 0x5a5a5a5a) return 1;
    for (unsigned i = 0; i < sizeof wire; ++i)
        if (wire[i] != 0x5a) return 1;
    return 0;
}

static int check_rejected_reads(void)
{
    KbdPolicyAction action = {.action = 0x5a};
    KbdPolicyKey key = {.keycode = 0x5a};

    /* While exclusive, Action's target reports BUSY and a non-WM Key
     * target reports INVAL. The same ranges fault first on the user path. */
    exclusive = 1;
    denied_write_addr = (u32)&action;
    if (api.kbd_policy_action_read(&action, 1) != OS32_ERR_BUSY) return 1;
    user = 1;
    if (!__builtin_setjmp(fault_jump)) {
        api.kbd_policy_action_read(&action, 1);
        return 1;
    }
    denied_write_addr = (u32)&key;
    if (!__builtin_setjmp(fault_jump)) {
        api.kbd_policy_key_read(&key, 1);
        return 1;
    }
    exclusive = 0;
    caller = 2;
    denied_write_addr = (u32)&action;
    if (!__builtin_setjmp(fault_jump)) {
        api.kbd_policy_action_read(&action, 1);
        return 1;
    }
    user = 0;
    if (api.kbd_policy_action_read(&action, 1) != OS32_ERR_BUSY ||
        api.kbd_policy_key_read(&key, 1) != OS32_ERR_INVAL) return 1;
    caller = 1;
    denied_write_addr = 0;
    return action.action != 0x5a || key.keycode != 0x5a;
}

static int check_row_limit(int public)
{
    static u8 wire[16 + 1025 * 16] = {'I','K','M','1',2,0,16,0,0,4};
    u32 count;
    for (unsigned i = 0; i < 1024; ++i) {
        u8 *row = wire + 16 + i * 16;
        row[0] = 2;
        row[2] = 2;
        row[4] = i / 5;
        row[6] = i % 5;
        row[8] = 65;
    }
    wire[8] = 0;
    if (public) {
        if (api.kbd_policy_set(wire, sizeof wire - 16)) return 1;
        u32 generation = ikm_policy_generation();
        wire[8] = 1;
        return api.kbd_policy_set(wire, sizeof wire) != OS32_ERR_INVAL ||
               ikm_policy_generation() != generation;
    }
    if (ikm_policy_set(wire, sizeof wire - 16, 0, 0)) return 1;
    wire[8] = 1;
    return ikm_wire_header(wire, sizeof wire, &count) != OS32_ERR_INVAL;
}

/* Physical Ctrl+C from the machine descriptor, through both public exits. */
static int terminal_interrupt(void)
{
#ifdef __PPC__
    const u16 control = 0xe0, letter = 6;
#else
    const u16 control = KEY_CTRL, letter = 0x2b;
#endif
    KmKey k = {.src = 1, .generation = 1, .down = 1, .keycode = control};
    KbdPolicyAction event;
    if (api.kbd_policy_context_set(INPUT_CONTEXT_LINE_EDIT, INPUT_CONTEXT_ISIG | INPUT_CONTEXT_ICANON) ||
        api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_ACTION) || input_capture_key(&k)) return 1;
    legacy_cooked_push('x');
    k.keycode = letter;
    tick_count = 73;
    if (input_capture_key(&k) || input_capture_key(&k)) return 1;
    legacy_cooked_push('y');
    if (api.kbd_policy_action_read(&event, 1) || legacy_cooked_take() != 'x' ||
        legacy_cooked_take() != -1) return 1;
    k.down = 0;
    if (input_capture_key(&k) || api.kbd_policy_action_read(&event, 1) != 1 ||
        event.action != KBD_POLICY_ACTION_CANCEL_LINE || event.time_ms != 73 ||
        event.command_gen || event.value || api.kbd_policy_action_read(&event, 1) ||
        legacy_cooked_take() != 'y' ||
        legacy_cooked_take() != -1) return 1;
    /* The same profile-selected EOF arrives between two cooked reads.
     * On PC-98 only the following Enter can confirm SUB. */
    KmKey eof_key = k;
#ifdef __PPC__
    eof_key.keycode = 7; /* Ctrl+D */
    const int confirm = 0;
#else
    eof_key.keycode = 0x29; /* Ctrl+Z */
    const int confirm = 13;
#endif
    for (int preceding = 0; preceding < 2; ++preceding) {
        if (preceding) legacy_cooked_push(13);
        eof_key.down = 1;
        if (input_capture_key(&eof_key)) return 1;
        eof_key.down = 0;
        if (input_capture_key(&eof_key)) return 1;
        if (!preceding) legacy_cooked_push(13);
        if (preceding && (api.kbd_policy_action_read(&event, 1) ||
                          legacy_cooked_take() != 13)) return 1;
        if (legacy_cooked_take() != -1 || api.kbd_policy_action_read(&event, 1) != 1 ||
            event.action != KBD_POLICY_ACTION_EOF_INPUT || event.value != confirm) return 1;
        if (!preceding && legacy_cooked_take() != 13) return 1;
    }
    if (api.kbd_policy_command_begin()) return 1;
    k.down = 1;
#ifndef __PPC__
    KbdPolicySnapshot dst;
    u32 reason;
    if (input_capture_key(&k) || input_context_snapshot(&dst) || !dst.command_gen ||
        input_interrupt_take(&dst, &reason) || reason != KBD_POLICY_ACTION_INTERRUPT ||
        api.kbd_policy_action_read(&event, 1) || legacy_cooked_take() != -1) return 1;
#else
    if (input_capture_key(&k) || api.kbd_policy_action_read(&event, 1) != 1 ||
        event.action != KBD_POLICY_ACTION_INTERRUPT || !event.command_gen ||
        legacy_cooked_take() != -1) return 1;
#endif
    k.down = 0;
    if (input_capture_key(&k) || api.kbd_policy_command_end() ||
        api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_BYTE)) return 1;
    k.down = 1;
    if (input_capture_key(&k) || (legacy_cooked_take() & 255) != 3) return 1;
    k.down = 0;
    if (input_capture_key(&k)) return 1;
#ifdef __PPC__
    if (api.kbd_policy_command_begin()) return 1;
    for (unsigned chord = 0; chord < 2; ++chord) {
        if (chord) {
            k.keycode = control;
            if (input_capture_key(&k)) return 1;
            k.keycode = 0xe3; /* left Command */
            k.down = 1;
            if (input_capture_key(&k)) return 1;
            k.keycode = 0x37; /* period */
        }
        k.down = 1;
        legacy_cooked_push('e');
        if (input_capture_key(&k) || api.kbd_policy_action_read(&event, 1) != 1 ||
            event.action != KBD_POLICY_ACTION_INTERRUPT || !event.command_gen ||
            legacy_cooked_take() != 'e' || legacy_cooked_take() != -1) return 1;
        k.down = 0;
        if (input_capture_key(&k)) return 1;
    }
    k.keycode = 0xe3;
    if (input_capture_key(&k) || api.kbd_policy_command_end()) return 1;
#endif
    k.keycode = control;
    return input_capture_key(&k) || api.kbd_policy_context_set(INPUT_CONTEXT_RUNNING, INPUT_CONTEXT_ISIG);
}

static int terminal_head, bridge_gui;
#ifndef __PPC__
#include "sys/kern/ime/ime.h"
#include "sys/kern/ime/kkc.h"
static int interrupt_on_terminal;
#endif
int appslot_gfx_owner(void) { return bridge_gui ? 2 : 0; }
int con_sink_reader_get(void) { return CON_SINK_NO_READER; }
static int launch_intr;
int launch_intr_read(int id) { (void)id; int hit = launch_intr; launch_intr = 0; return hit; }
i32 launch_child(i32 owner) { (void)owner; return 0; }
static int terminal_peek(void) { return terminal_head; }
static int inject_peek(void) { u8 byte; return kbd_inject_peek(&byte) ? byte : -1; }
static int terminal_take(void) { int b = terminal_head; terminal_head = -1; return b; }
static int inject_take(void) { u8 byte; return kbd_inject_take(&byte) ? byte : -1; }
static int terminal_on(void)
{
#ifndef __PPC__
    /* Publish the same request as a physical Ctrl+C before the UART take. */
    if (interrupt_on_terminal && !--interrupt_on_terminal) {
        KbdPolicySnapshot dst;
        if (input_test_irq || input_context_snapshot(&dst) ||
            input_interrupt_capture(&dst, KBD_POLICY_ACTION_INTERRUPT)) __builtin_trap();
    }
#endif
    return 1;
}
static int gui_on(void) { return bridge_gui; }
static int pending(void) { return input_interrupt_pending_for(1, appslots[1].exec_gen, 1); }
static int (*wait_pending)(void) = pending;
int ring3_wait_pending(void) { return wait_pending(); }
int exec_park_kbd(void) { return 0; }
int exec_park_poll(u32 tick) { return 0; }
#ifdef __PPC__
int rshell_active;
int con_sink_capture_active(void) { return 0; }
#endif
void idle_wait_step(void) { __builtin_trap(); }

static int bridge_bytes(void)
{
    static const struct InputLegacyProvider provider = {
        .terminal_enabled = terminal_on, .terminal_try = terminal_take, .terminal_peek = terminal_peek,
        .gui_active = gui_on, .inject_try = inject_take, .inject_peek = inject_peek,
#ifndef __PPC__
        .read_cooked = input_read_cooked,
#endif
    };
    KbdPolicySnapshot dst;
    u32 reason;
    input_legacy_register(&provider);
    if (api.kbd_policy_command_begin() || input_context_snapshot(&dst)) return 1;
    terminal_head = 3;
    if (input_legacy_try(IL_LOCAL_CHAR) != -1 || input_legacy_peek(IL_KEY) != 3 ||
        input_legacy_peek(IL_KEY) != 3 || pending()) return 1;
    bridge_gui = 1;
    const u8 injected[] = {3, 3};
    appslots[2].parent = APP_ID_SHELL;
    if (kbd_inject(injected, sizeof injected) != sizeof injected ||
        input_legacy_peek(IL_KEY) != -1 || input_legacy_try(IL_KEY) != -1) return 1;
    if (api.kbd_policy_reset()) return 1;
    executing = 2;
    if (input_legacy_peek(IL_KEY) != 3 ||
        input_legacy_wait(IL_CHAR, 1) != 3 || pending()) return 1;
    if (input_legacy_try(IL_CHAR) != 3 || input_legacy_try(IL_KEY) != -1 || pending()) return 1;
    executing = 0;
    appslots[2].parent = 0;
    bridge_gui = 0;
#ifndef __PPC__
    terminal_head = 'x';
    interrupt_on_terminal = 2; /* After the wait's empty cooked read. */
    if (input_legacy_wait(IL_CHAR, 1) != -1 || terminal_head != 'x' ||
        input_interrupt_take(&dst, &reason) || reason != KBD_POLICY_ACTION_INTERRUPT ||
        input_legacy_wait(IL_CHAR, 1) != 'x') return 1;
    terminal_head = 'y';
    interrupt_on_terminal = 1; /* Try selects UART before cooked. */
    if (input_legacy_try(IL_CHAR) != -1 || terminal_head != 'y' ||
        input_interrupt_take(&dst, &reason) || reason != KBD_POLICY_ACTION_INTERRUPT ||
        input_legacy_try(IL_CHAR) != 'y') return 1;
    terminal_head = 0xe3;
    if (input_legacy_try(IL_KEY) != 0xe3) return 1;
#endif
    input_legacy_register(0);
    ikm_policy_owner_exit(1, 1);
    return api.kbd_policy_command_end();
}

#ifndef __PPC__
#include "uart_irq.inc"

int services_public = 1;
const IME_Render g_ime_render_tvram;
/* Cancel must restore the input line without querying any candidates. */
Kkc *ime_kkc_active(void) { __builtin_trap(); }
int kkc_text(const Kkc *k, u32 i, char *out, u32 cap) { __builtin_trap(); }
int ime_display_preedit_row(void) { return 24; }
int ime_display_cols(void) { return 80; }
void ime_display_restore(int top, int rows) { (void)top; (void)rows; }
void tvram_set_scroll_reserve(int rows) { (void)rows; }
int fep_services_public(void) { return 1; }
static u32 applied_ime;
int __wrap_ime_apply_absolute(u32 action)
{
    applied_ime = action;
    return 0;
}

static int hid_tap(u8 usage)
{
    KmKey key = {.src = 2, .generation = 1, .keycode = usage, .down = 1};
    if (input_capture_key(&key)) return 1;
    key.down = 0;
    return input_capture_key(&key);
}

#ifdef CHECK_EXEC_CAPTURE
static void interrupt_before_pop(void)
{
    KbdPolicySnapshot s;
    if (input_context_snapshot(&s) || input_interrupt_capture(&s, KBD_POLICY_ACTION_INTERRUPT))
        __builtin_trap();
}

static int running_capture(void)
{
    static const struct InputLegacyProvider provider = { .capture_ime = input_capture_ime };
    KbdPolicySnapshot dst;
    u32 reason;
    KmKey key = {.src = 1, .generation = 1, .down = 1, .keycode = 0x37};
    if (api.kbd_policy_command_begin() || input_context_snapshot(&dst)) return 1;
    /* RLDN has a legacy byte of 03. Leave it in the typeahead. */
    if (input_capture_key(&key)) return 1;
    key.down = 0;
    if (input_capture_key(&key) || !input_interrupt_take(&dst, &reason)) return 1;
    input_legacy_register(&provider);
    kbd_policy_ime_state(1, dst.owner, dst.command_gen);
    key.keycode = KEY_STOP;
    key.down = 1;
    if (input_capture_key(&key) || input_ime_cancel_take(&dst) ||
        !input_interrupt_take(&dst, &reason)) return 1;
    key.down = 0;
    if (input_capture_key(&key)) return 1;
    key.down = 1;
    key.keycode = KEY_CTRL;
    if (input_capture_key(&key)) return 1;
    key.keycode = 0x2b; /* Ctrl+C cancels composition once. */
    if (input_capture_key(&key) || input_ime_cancel_take(&dst) ||
        !input_ime_cancel_take(&dst) || !input_interrupt_take(&dst, &reason)) return 1;
    key.down = 0;
    if (input_capture_key(&key)) return 1;
    key.keycode = KEY_CTRL;
    if (input_capture_key(&key)) return 1;
    key.keycode = KEY_STOP;
    kbd_policy_ime_state(0, 0, 0);
    key.down = 0;
    if (input_capture_key(&key)) return 1;
    key.down = 1;
    if (input_capture_key(&key)) return 1;
    key.down = 0;
    if (input_capture_key(&key)) return 1;
    key.keycode = KEY_CTRL;
    key.down = 1;
    if (input_capture_key(&key)) return 1;
    key.keycode = 0x2b;
    if (input_capture_key(&key) || input_interrupt_coalesced_count() != 1 ||
        input_interrupt_take(&dst, &reason) || reason != KBD_POLICY_ACTION_INTERRUPT ||
        !input_interrupt_take(&dst, &reason) || legacy_cooked_take() != 0x3703 ||
        legacy_cooked_take() != -1) return 1;
    key.down = 0;
    if (input_capture_key(&key) || api.kbd_policy_context_set(INPUT_CONTEXT_RUNNING, 0)) return 1;
    key.down = 1;
    if (input_capture_key(&key) || (legacy_cooked_take() & 255) != 3 ||
        api.kbd_policy_context_set(INPUT_CONTEXT_RUNNING, INPUT_CONTEXT_ISIG) ||
        input_capture_key(&key) || !input_interrupt_take(&dst, &reason) ||
        (legacy_cooked_take() & 255) != 3) return 1;
    key.down = 0;
    if (input_capture_key(&key)) return 1;
    key.keycode = KEY_CTRL;
    input_legacy_register(0);
    if (input_capture_key(&key)) return 1;
    /* Remap RUNNING VINTR to e, then receive a second M6 request before take. */
    const u8 settings[] = {'I','K','M','1',2,0,16,0,1,0,0,0,0,0,0,0,
        KBD_POLICY_ROW_TERM,KBD_POLICY_PROFILE_PC98_CUI,INPUT_CONTEXT_RUNNING,0,
        KBD_POLICY_TERM_VINTR,0,0,0,'e',0,0,0,0,0,0,0};
    if (api.kbd_policy_set(settings, sizeof settings)) return 1;
    key.keycode = 0x12;
    key.down = 1;
    KbdPolicySnapshot later = dst;
    ++later.command_gen;
    if (input_capture_key(&key) || input_interrupt_capture(&later, 99) ||
        input_interrupt_take(&dst, &reason) || reason != KBD_POLICY_ACTION_INTERRUPT ||
        legacy_cooked_take() != -1) return 1;
    key.down = 0;
    if (input_capture_key(&key) || api.kbd_policy_reset()) return 1;
    key.down = 1;
    if (input_capture_key(&key)) return 1; /* e before STOP */
    key.down = 0;
    if (input_capture_key(&key)) return 1;
    key.keycode = KEY_STOP;
    key.down = 1;
    KbdPolicyAction event;
    static const struct InputLegacyProvider wait = {.try_key = legacy_cooked_take,
        .wait_prepare = interrupt_before_pop, .read_cooked = input_read_cooked};
    input_legacy_register(&wait);
    executing = 2;
    if (input_capture_key(&key) || api.kbd_policy_action_read(&event, 1) != OS32_ERR_BUSY) return 1;
    executing = 0;
    u32 before_wait = input_interrupt_coalesced_count();
    if (input_legacy_wait(IL_CHAR, 1) != -1 || input_interrupt_coalesced_count() != before_wait ||
        api.kbd_policy_action_read(&event, 1) != 1 ||
        event.action != KBD_POLICY_ACTION_INTERRUPT || event.command_gen != dst.command_gen)
        return 1;
    launch_intr = 1; /* max=0 では通知を降ろさない */
    api.kbd_policy_action_read(&event, 0);
    event = (KbdPolicyAction){0};
    if (!launch_intr || api.kbd_policy_action_read(&event, 1) != 1 ||
        event.action != KBD_POLICY_ACTION_INTERRUPT || launch_intr) return 1;
    /* No request at entry: the provider publishes it just before dequeue. */
    if (input_legacy_wait(IL_CHAR, 1) != -1 || api.kbd_policy_action_read(&event, 1) != 1) return 1;
    input_legacy_register(0);
    key.down = 0;
    return input_capture_key(&key) || api.kbd_policy_command_end() ||
           (legacy_cooked_take() & 255) != 'e' || legacy_cooked_take() != -1;
}
#endif

enum { PENDING_ON = 1, PENDING_OFF = 2, PENDING_CANCEL = 4 };

static int reset_case(unsigned pending, int terminal, int chars, const KbdPolicySnapshot *dst)
{
    KbdPolicyAction event;
    int key;
    IME_State *ime = ime_suspend_state();
    ime->mode = IME_MODE_KATAKANA;
    ime->state = IME_ST_CANDLIST;
    ime->kana_len = ime->converting = ime->result_count = 1;
    ime->rk.preedit[0] = 'k';
    kbd_policy_ime_state(1, dst->owner, dst->command_gen);
    applied_ime = 0;
    if ((chars && hid_tap(4)) ||
        ((pending & PENDING_ON) && hid_tap(0x90)) ||
        ((pending & PENDING_OFF) && hid_tap(0x91)) ||
        ((pending & PENDING_CANCEL) && hid_tap(0x48)) ||
        (chars && hid_tap(5))) return 1;
    if (terminal) {
        KmKey ctrl = {.src = 2, .generation = 1, .keycode = 0xe0, .down = 1};
        if (input_capture_key(&ctrl) || hid_tap(0x1d)) return 1; /* Ctrl+Z */
        ctrl.down = 0;
        if (input_capture_key(&ctrl)) return 1;
    }
    if (!!input_ime_cancel_pending() != !!(pending & PENDING_CANCEL) ||
        api.kbd_policy_reset() || api.kbd_policy_action_read(&event, 1)) return 1;
    KbdPolicySnapshot after;
    if (input_context_snapshot(&after) || after.context != dst->context || after.flags != dst->flags) return 1;
    KbdPolicyImeSnapshot snapshot;
    input_ime_snapshot(&snapshot);
    if (snapshot.active || ime->mode != IME_MODE_KATAKANA || ime->state != IME_ST_INPUT ||
        ime->kana_len || ime->converting || ime->result_count || ime->rk.preedit[0] ||
        fep_read_try(&key) != IR_EMPTY || applied_ime) return 1;

    /* The first composition under the new table accepts STOP once. */
    kbd_policy_ime_state(1, dst->owner, dst->command_gen);
    if (hid_tap(0x48) || fep_read_try(&key) != IR_RECHECK ||
        input_ime_cancel_take(dst) || input_ime_cancel_take(dst) == 0) return 1;
    kbd_policy_ime_state(0, 0, 0);
    return hid_tap(0x91) || fep_read_try(&key) != IR_RECHECK || applied_ime != INPUT_IME_OFF ||
           hid_tap(0x90) || fep_read_try(&key) != IR_RECHECK || applied_ime != INPUT_IME_ON ||
           fep_read_try(&key) != IR_EMPTY;
}

/* Check the shell Action exit and the normal FEP key exit together. */
static int terminal_escape(const KbdPolicySnapshot *dst)
{
    KbdPolicyAction event;
    int key;
    kbd_policy_ime_state(1, dst->owner, dst->command_gen);
    if (hid_tap(0x29) || api.kbd_policy_action_read(&event, 1) ||
        fep_read_try(&key) != IR_KEY || (key & 255) != 27 ||
        fep_read_try(&key) != IR_EMPTY) return 124;
    const u8 esc[] = {27};
    rshell_active = 1;
    if (uart_receive(esc, sizeof esc, 0, 0) || serial_trygetchar() != 27 ||
        api.kbd_policy_action_read(&event, 1)) return 125;
    kbd_policy_ime_state(0, 0, 0);
    if (uart_receive(esc, sizeof esc, 0, 0) || serial_has_data() ||
        api.kbd_policy_action_read(&event, 1) != 1 ||
        event.action != KBD_POLICY_ACTION_CANCEL_LINE) return 126;
    rshell_active = 0;
    if (hid_tap(0x29) || api.kbd_policy_action_read(&event, 1) != 1 ||
           event.action != KBD_POLICY_ACTION_CANCEL_LINE ||
           fep_read_try(&key) != IR_EMPTY) return 127;
    return 0;
}

static int reset_pending_ime(void)
{
    static const struct InputLegacyProvider provider = {
        .capture_ime = input_capture_ime, .flush_actions = input_ime_action_flush,
        .read_cooked = input_read_cooked, .try_key = legacy_cooked_take
    };
    int key;
    KbdPolicySnapshot dst;
    input_legacy_register(&provider);
    if (km_source_bind(2, 1, KM_MAP_HID) ||
        api.kbd_policy_context_set(INPUT_CONTEXT_LINE_EDIT, INPUT_CONTEXT_ICANON | INPUT_CONTEXT_ISIG) ||
        api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_ACTION) || input_context_snapshot(&dst)) return 1;
    /* INPUT_KEYMAP_DESIGN §3: LANG1/LANG2 are absolute. Whether LANG1 also moves
     * the Kana lock is left to the mouse-key rework and is not fixed here. */
    FAIL_IF(hid_tap(0x90) ||
            fep_read_try(&key) != IR_RECHECK || applied_ime != INPUT_IME_ON ||
            hid_tap(0x91) || fep_read_try(&key) != IR_RECHECK ||
            applied_ime != INPUT_IME_OFF, "LANG1/LANG2 absolute action");
    u8 lock = input_key_mods() & SHIFT_KANA;
    FAIL_IF(hid_tap(0x88) || (input_key_mods() & SHIFT_KANA) == lock,
            "International2 did not toggle Kana");
    /* Typeahead keeps its order around the IME action. */
    applied_ime = 0;
    FAIL_IF(hid_tap(4) || hid_tap(0x90) || hid_tap(5), "typeahead around LANG1");
    FAIL_IF(fep_read_try(&key) != IR_KEY || (key & 255) != 'a' || applied_ime, "LANG1 before a");
    FAIL_IF(fep_read_try(&key) != IR_RECHECK || applied_ime != INPUT_IME_ON, "LANG1 after a");
    FAIL_IF(fep_read_try(&key) != IR_KEY || (key & 255) != 'b', "b after LANG1");
    FAIL_IF((input_key_mods() & SHIFT_KANA) && hid_tap(0x88), "clear the Kana lock");
    KmKey kana = {.src = 1, .generation = 1, .keycode = KEY_KANA, .down = 1};
    FAIL_IF(input_capture_key(&kana) || !(input_key_mods() & SHIFT_KANA), "native Kana make");
    kana.down = 0;
    FAIL_IF(input_capture_key(&kana) || (input_key_mods() & SHIFT_KANA), "native Kana break");
    int escape = terminal_escape(&dst);
    if (escape) return escape;
    input_ime_reset_register(ime_cancel_input);
    for (unsigned pending = 0; pending < 8; ++pending)
        for (int terminal = 0; terminal <= 1; ++terminal)
            for (int chars = 0; chars <= 1; ++chars)
                if (reset_case(pending, terminal, chars, &dst)) return 1;
    /* Enter ends the first edit. A and ESC wait for the next prompt while
     * the BYTE reader receives B. Reset must empty both readers. */
    KbdPolicyAction event;
    if (hid_tap(0x28) || hid_tap(4) || hid_tap(0x29) ||
        fep_read_try(&key) != IR_KEY || (key & 255) != 13 ||
        api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_BYTE) || hid_tap(5) ||
        (legacy_cooked_peek() & 255) != 'b' || api.kbd_policy_reset() ||
        fep_read_try(&key) != IR_EMPTY ||
        api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_ACTION) ||
        fep_read_try(&key) != IR_EMPTY || api.kbd_policy_action_read(&event, 1) ||
        hid_tap(6) || fep_read_try(&key) != IR_KEY || (key & 255) != 'c') return 1;
    input_ime_reset_register(0);
    kbd_policy_ime_state(0, 0, 0);
    /* Discarding cooked outside policy publication also frees stale positions. */
    if (hid_tap(4) || hid_tap(0x90) || hid_tap(5)) return 1;
    legacy_cooked_flush();
    if (hid_tap(0x91) || fep_read_try(&key) != IR_RECHECK || applied_ime != INPUT_IME_OFF) return 1;
    km_source_unbind(2, 1);
    input_legacy_register(0);
    return api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_BYTE) ||
           api.kbd_policy_context_set(INPUT_CONTEXT_RUNNING, INPUT_CONTEXT_ISIG);
}

static int terminal_bsd_keys(void)
{
    u8 exact[] = {'I','K','M','1',2,0,16,0,1,0,0,0,0,0,0,0,
        3,0,1,0,0x1d,0,0,0,0,0xf5,0,0,1,0,0,0};
    const u8 ops[] = {0x1b, 0x7a, 0x1a}; /* fkey1, fkey96, ignored scr16 */
    KmKey key = {.src = 1, .generation = 1, .keycode = 0x1d};
    KbdPolicyAction event;
    for (unsigned i = 0; i < sizeof ops; ++i) {
        exact[29] = ops[i];
        if (api.kbd_policy_set(exact, sizeof exact)) return 1;
        key.down = 1;
        if (input_capture_key(&key) || legacy_cooked_take() != 0x1d00) return 1;
        key.down = 0;
        if (input_capture_key(&key) ||
            api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_ACTION)) return 1;
        key.down = 1;
        if (input_capture_key(&key) || input_capture_key(&key)) return 1;
        key.down = 0;
        if (input_capture_key(&key)) return 1;
        if (ops[i] != 0x1a &&
            (api.kbd_policy_action_read(&event, 1) != 1 ||
             event.action != KBD_POLICY_ACTION_BSD_SPECIAL || event.value != ops[i] ||
             legacy_cooked_take() != -1)) return 1;
        if (api.kbd_policy_action_read(&event, 1) ||
            api.kbd_policy_delivery_set(KBD_POLICY_DELIVERY_BYTE)) return 1;
    }
    return api.kbd_policy_reset();
}
#endif

static int test_provider(void)
{
    KbdPolicySnapshot snapshot;
    KbdPolicyAction action = {7, 0, 123, 4}, out = {0};
    KbdPolicyKey key = {.keycode = 37}, key_out = {0};
    u8 base[] = {'I','K','M','1',2,0,16,0,1,0,0,0,0,0,0,0,
                 2,0,2,0,37,0,0,0,65,0,0,0,0,0,0,0};
    u8 readback[sizeof base];
    u32 needed;
    bind_policy(&api);
    if (KAPI_VERSION < 92 || check_guards() ||
        check_get_fault(0) || check_get_fault(1)) return 19;
    if (check_unavailable(base, sizeof base)) return 2;
    user = 1;
    if (check_unavailable(base, sizeof base)) return 2;
    user = 0;
#ifdef __PPC__
    input_bridge_boot(IKM_PLATFORM_MAC, 0);
#else
    u16 generation;
    static const InputOps uart = { .terminal_try = serial_trygetchar, .terminal_peek = serial_peekchar };
    input_register(&uart);
    input_bridge_boot(IKM_PLATFORM_PC98, &pc98_jp_backend);
    if (pc98_input_keymap_register(&generation) != 1) return 3;
#endif
#ifdef FAIL_INIT
#ifdef __PPC__
    if (km_source_bind(1, 1, KM_MAP_HID)) return 3;
    const u16 keys[] = {4, 40};
#else
    const u16 keys[] = {0x1d, 0x1c};
#endif
    KmSource source;
    KmState state = {0};
    KmEvalResult result;
    if (km_source_lookup(1, 1, &source)) return 15;
    for (int gui = 1; gui >= 0; --gui) {
        kbd_set_gui_mode(gui);
        for (int i = 0; i < (gui ? 1 : 2); ++i) {
            if (km_eval(source.map, keys[i], &state, &result)) return 16;
            km_legacy_compat(&result);
            input_emit_keymap(&result, 1, 1, 0, 0);
        }
        if (gui) {
            int raw = legacy_raw_take();
            if (raw != (0x1d | KBD_RAW_MAKE) || write_gui_raw(&raw) != sizeof raw ||
                legacy_raw_take() != -1 ||
                legacy_cooked_take() != -1) return 17;
        } else if (!legacy_shell_dispatch() || legacy_raw_take() != -1) return 18;
    }
    return diagnostics != 1 || check_unavailable(base, sizeof base);
#endif
#ifdef __PPC__
    if (km_source_bind(1, 1, KM_MAP_HID)) return 3;
    /* Default GUI bindings use logical Command from either HID side. */
    u8 binding;
    if (ikm_policy_action(KBD_POLICY_PROFILE_MAC_GUI, INPUT_CONTEXT_GUI, KM_MAP_HID,
                          0x2b, 0x0f, KM_MOD_COMMAND, &binding) ||
        binding != KBD_POLICY_ACTION_SWITCH_APP ||
        ikm_policy_action(KBD_POLICY_PROFILE_MAC_GUI, INPUT_CONTEXT_GUI, KM_MAP_HID,
                          0x1a, 0x11, KM_MOD_COMMAND, &binding) ||
        binding != KBD_POLICY_ACTION_CLOSE) return 84;
#endif
    if (diagnostics) return 3;
    appslots[1].exec_gen = 1;
    appslots[2].exec_gen = 2;
    input_context_discard_register(discard);
    if (input_context_owner_register(1, 1, 0, 0) || input_context_owner_select(1, 1) ||
        input_context_owner_register(2, 2, 1, 1) || input_context_snapshot(&snapshot))
        return 4;
    if (terminal_interrupt()) return 99;
#ifdef CHECK_EXEC_CAPTURE
    /* Probe physical capture before the bridge, which shares terminal policy. */
    if (running_capture()) return 114;
#endif
    if (bridge_bytes()) return 115;
#ifndef __PPC__
    int uart_result = uart_irq();
    if (uart_result) return uart_result;
    int reset = reset_pending_ime();
    if (reset) return reset == 1 ? 113 : reset;
    if (terminal_bsd_keys()) return 112;
    ikm_policy_owner_exit(1, 1);
#endif
    if (check_row_limit(0)) return 3;
    /* Carry the real public read and its raw mirror into the window pump. */
    KmKey press = { .src = 1, .generation = 1, .down = 1,
#ifdef __PPC__
        .keycode = 4
#else
        .keycode = 0x1d
#endif
    };
    kbd_set_gui_mode(1);
    if (input_capture_key(&press) || api.kbd_policy_key_read(&key_out, 1) != 1)
        return 85;
    int mirror = legacy_raw_take();
    extern int write_gui_raw(const int *);
    if (write_gui_raw(&mirror) != 4) return 85;
    for (unsigned i = 0; i < sizeof key_out; i += 4) {
        int word;
        __builtin_memcpy(&word, (const u8 *)&key_out + i, 4);
        if (write_gui_raw(&word) != 4) return 85;
    }
    if (api.kbd_policy_key_read(&key_out, 1)) return 85;
    press.down = 0;
    if (input_capture_key(&press) || api.kbd_policy_reset() ||
        api.kbd_policy_key_read(&key_out, 1)) return 85;
    /* Capture default Copy from the machine keyboard, including its break. */
#ifdef __PPC__
    unsigned modifier = 0xe3, letter = 6;
#else
    unsigned modifier = KEY_CTRL, letter = 0x2b;
    u8 direction;
    for (unsigned shift = 0; shift <= 1; ++shift)
        if (ikm_policy_action(2, INPUT_CONTEXT_GUI, KM_MAP_EXACT, KEY_TAB, KEY_TAB,
                              KM_MOD_ALT | shift, &direction) ||
            direction != KBD_POLICY_ACTION_SWITCH_APP) return 86;
#endif
    press.down = 1;
    press.keycode = modifier;
    if (input_capture_key(&press) || api.kbd_policy_key_read(&key_out, 1) != 1) return 87;
    press.keycode = letter;
    for (int down = 1; down >= 0; --down) {
        press.down = down;
        if (input_capture_key(&press) || api.kbd_policy_key_read(&key_out, 1) != 1 ||
            key_out.action != KBD_POLICY_ACTION_COPY) return 88;
        for (unsigned i = 0; i < sizeof key_out; i += 4) {
            int word;
            __builtin_memcpy(&word, (const u8 *)&key_out + i, 4);
            if (write_gui_raw(&word) != 4) return 88;
        }
    }
    press.keycode = modifier;
    if (input_capture_key(&press) || api.kbd_policy_key_read(&key_out, 1) != 1) return 89;
    press.keycode = letter;
    u32 drops = legacy_raw_dropped();
    for (unsigned i = 0; i < 150; ++i) {
        press.down = !(i & 1);
        if (input_capture_key(&press) || api.kbd_policy_key_read(&key_out, 1) != 1) return 90;
    }
    if (legacy_raw_dropped() != drops) return 91;
    for (unsigned i = 0; i < 130; ++i) {
        press.down = !(i & 1);
        if (input_capture_key(&press)) return 92;
    }
    if (legacy_raw_dropped() != drops + 2) return 93;
    kbd_set_gui_mode(0);
    if (check_row_limit(1)) return 3;
    ikm_policy_owner_exit(1, 1);
    if (api.kbd_policy_context_set(INPUT_CONTEXT_RUNNING, INPUT_CONTEXT_ISIG) ||
        api.kbd_policy_command_begin() || api.kbd_policy_command_end()) return 13;
    if (ikm_policy_set(base, sizeof base, 0, 0) || api.kbd_policy_set(base, sizeof base) ||
        api.kbd_policy_reset()) return 5;
    if (check_get_fault(0) || check_get_fault(1)) return 19;
    if (api.kbd_policy_get(NULL, 0, &needed) != OS32_ERR_FULL || needed != 16) return 20;
    readback[0] = 0x5a;
    if (api.kbd_policy_get(readback, 1, &needed) != OS32_ERR_FULL ||
        needed != 16 || readback[0] != 0x5a) return 20;
    /* A GUI child can run while the shell still owns input focus. */
    caller = 2;
    if (api.kbd_policy_reset() != OS32_ERR_BUSY || api.kbd_policy_command_begin() != OS32_ERR_BUSY ||
        api.kbd_policy_command_end() != OS32_ERR_BUSY) return 5;
    caller = 1;
    ikm_policy_owner_exit(1, 1);
    if (api.kbd_policy_get(readback, sizeof base, &needed) || needed != sizeof base) return 7;
    for (unsigned i = 0; i < needed; ++i)
        if (readback[i] != base[i]) return 8;
    key.map_generation = ikm_policy_generation() - 1;
    if (input_delivery_key(&snapshot, &key)) return 14;
    key.map_generation = ikm_policy_generation();
    if (api.kbd_policy_delivery_set(1) || !input_delivery_action(&snapshot, &action) ||
        !input_delivery_key(&snapshot, &key)) return 9;
    if (check_rejected_reads()) return 21;
    exclusive = 1;
    caller = 2;
    user = 1;
    if (api.kbd_policy_key_read(&key_out, 1) != OS32_ERR_INVAL) return 10;
    caller = 1;
    if (api.kbd_policy_action_read(0, 0) != OS32_ERR_BUSY ||
        ikm_policy_key_read(2, 2, 0, &key_out, 1) != OS32_ERR_INVAL) return 10;
    exclusive = 0;
    if (api.kbd_policy_action_read(NULL, 0) ||
        api.kbd_policy_action_read(NULL, 1) != OS32_ERR_INVAL ||
        api.kbd_policy_key_read(NULL, 0) != OS32_ERR_INVAL) return 10;
    user = 0;
    if (api.kbd_policy_key_read(NULL, 0)) return 10;
    if (api.kbd_policy_action_read(&out, 1) != 1 || out.action != action.action ||
        out.command_gen != action.command_gen || out.time_ms != action.time_ms ||
        out.value != action.value || api.kbd_policy_key_read(&key_out, 1) != 1 ||
        key_out.keycode != key.keycode || key_out.map_generation != key.map_generation)
        return 11;
    caller = 2;
    pump_busy = 1;
    if (api.kbd_policy_key_read(NULL, 0) != OS32_ERR_INVAL) return 22;
    ring3_wm_depth = 1;
    if (!input_delivery_key(&snapshot, &key) || api.kbd_policy_key_read(&key_out, 1) != 1)
        return 23;
    pump_busy = 0;
    if (api.kbd_policy_key_read(NULL, 0) != OS32_ERR_INVAL) return 24;
    handler_owner = APP_ID_SHELL;
    if (!input_delivery_key(&snapshot, &key) || api.kbd_policy_key_read(&key_out, 1) != 1 ||
        api.kbd_policy_key_read(&key_out, 1)) return 25;
    for (unsigned incoming = 0; incoming <= 1; ++incoming) {
        for (unsigned i = 0; i < 128; ++i) {
            key.time_ms = i;
            key.action = KBD_POLICY_ACTION_NONE;
            key.sc_down_repeat = KBD_POLICY_SC_DOWN;
            if (i == 5 || i == 64) key.sc_down_repeat |= KBD_POLICY_SC_REPEAT;
            if (!input_delivery_key(&snapshot, &key)) return 70;
        }
        key.sc_down_repeat = KBD_POLICY_SC_DOWN | KBD_POLICY_SC_REPEAT;
        if (input_delivery_key(&snapshot, &key)) return 71;
        key.sc_down_repeat = incoming ? KBD_POLICY_SC_DOWN : 0;
        key.action = KBD_POLICY_ACTION_SWITCH_APP;
        key.time_ms = 128;
        if (!input_delivery_key(&snapshot, &key)) return 72;
        for (unsigned i = 0; i <= 128; ++i) {
            if (i == 5) continue;
            if (api.kbd_policy_key_read(&key_out, 1) != 1 || key_out.time_ms != i ||
                (i == 128 && (key_out.action != KBD_POLICY_ACTION_SWITCH_APP ||
                              key_out.sc_down_repeat != key.sc_down_repeat)))
                return 73;
        }
        if (api.kbd_policy_key_read(&key_out, 1)) return 74;
    }
    for (unsigned i = 0; i < 128; ++i) {
        key.time_ms = i;
        key.sc_down_repeat = i % 2 ? 0 : KBD_POLICY_SC_DOWN;
        if (!input_delivery_key(&snapshot, &key)) return 75;
    }
    key.sc_down_repeat = KBD_POLICY_SC_DOWN | KBD_POLICY_SC_REPEAT;
    if (input_delivery_key(&snapshot, &key)) return 76;
    /* A plain Tab has no reserved seat among 128 unread transitions. */
    key.action = KBD_POLICY_ACTION_NONE;
    key.physical_mods = key.logical_mods = 0;
    key.keycode = 15;
    key.sc_down_repeat = 15 | KBD_POLICY_SC_DOWN;
    if (input_delivery_key(&snapshot, &key)) return 77;
    for (unsigned i = 0; i < 128; ++i)
        if (api.kbd_policy_key_read(&key_out, 1) != 1 || key_out.time_ms != i)
            return 78;
    handler_owner = 0;
    ring3_wm_depth = 0;
    caller = 1;
    /* The same foreground publishes a table before the WM polls. */
    for (unsigned reset = 0; reset < 2; ++reset) {
        key.map_generation = ikm_policy_generation();
        key.keycode = 0x1d;
        key.sc_down_repeat = key.keycode | KBD_POLICY_SC_DOWN;
        if (!input_delivery_key(&snapshot, &key)) return 79;
        key.sc_down_repeat = key.keycode;
        if (!input_delivery_key(&snapshot, &key)) return 79;
        if (reset ? api.kbd_policy_reset() : api.kbd_policy_set(base, sizeof base))
            return 80;
        if (api.kbd_policy_key_read(&key_out, 1) != 0) return 81;
    }
    key.map_generation = ikm_policy_generation();
    for (unsigned boundary = 0; boundary < 4; ++boundary) {
        if (input_context_snapshot(&snapshot) || !input_delivery_key(&snapshot, &key))
            return 82;
        int rc;
        switch (boundary) {
        case 0: rc = api.kbd_policy_context_set(INPUT_CONTEXT_GUI, 0); break;
        case 1: rc = api.kbd_policy_command_begin(); break;
        case 2: rc = api.kbd_policy_command_end(); break;
        default: rc = api.kbd_policy_delivery_set(0); break;
        }
        if (rc || api.kbd_policy_key_read(&key_out, 1)) return 83;
    }
    if (input_context_owner_select(2, 2) || input_delivery_action(&snapshot, &action))
        return 12;
    return 0;
}

int probe(void)
{
    const u8 wire[] = {'I','K','M','1',2,0,16,0,1,0,0,0,0,0,0,0,
                       8,2,1,0,0x34,0x12,0xcd,0xab,4,3,2,1,0x78,0x56,0x34,0x12};
    const u8 rust_wire[] = {RUST_WIRE};
    for (unsigned i = 0; i < sizeof wire; ++i)
        if (wire[i] != rust_wire[i]) return 1;
    IkmRow row;
    u32 count;
    if (ikm_wire_header(wire, sizeof wire, &count) || count != 1 ||
        ikm_wire_row(wire, sizeof wire, 0, &row)) return 1;
    if (row.kind != 8 || row.profile != 2 || row.context != 1 || row.flags ||
           row.index != 0x1234 || row.selector != 0xabcd ||
           row.value != 0x01020304 || row.aux != 0x12345678) return 1;
    return test_provider();
}
