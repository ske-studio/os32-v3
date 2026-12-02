#include "v86.c"
#include "sys/platform/pc98/input/mouse.c"
#include "check.h"

struct v86_session_state v86_session;
volatile u32 tick_count;
struct kdebug kdebug;
__attribute__((section(".ivt"), used, retain))
static const u16 ivt[512] = {[0x15 * 2] = 7, [0x15 * 2 + 1] = 0x3000};
__attribute__((section(".guest_stack"), used))
static volatile u16 stack[64];
__attribute__((section(".guest_code"), used))
static const u8 instructions[32] = {0xec, 0xec}; /* IN AL, DX twice */
static int polls, absolute_polls, rings, check_order;
static i16 sample;
static i8 motion;
static u8 expected_buttons;
void tss_set_esp0(u32 esp) {}
u32 tss_get_esp0(void) { return 0; }
int exec_setjmp(k_jmpbuf buf) { return 0; }
int platform_irq_reserved(unsigned line) { return 0; }
void irq_enable(unsigned line) {}
void irq_disable(unsigned line) {}
void input_work_invalidate_locked(void) {}
struct boot_fm *v86_sound_current(void) { return 0; }
int v86_bios_is_hle(u32 vector) { return 0; }
void v86_bios_dispatch(u32 *frame, u32 vector) { __builtin_trap(); }
int v86_sound_io(struct boot_fm *fm, u16 port, int write, u8 value, u32 *out)
{
    return 0;
}
u32 v86_io_in(u16 port, int size) { return v86_mouse_in(port); }
void v86_io_out(u16 port, int size, u32 value) { __builtin_trap(); }
void input_emit_in2(const InputEvent *e) { ++rings; }
u8 input_held_key(u8 src, u16 sc) { return 0; }
void input_merge_key(InputEvent *e, u8 old, u8 origin) { __builtin_trap(); }
int input_src_info(u8 src, u16 generation, u8 *kind, u8 *origin)
{
    *kind = INPUT_KIND_MOUSE;
    *origin = src == 1 ? INPUT_ORIGIN_NATIVE : INPUT_ORIGIN_USB;
    return 1;
}
int input_src_register(u8 kind, u8 origin, u16 *generation)
{
    *generation = 1;
    return 3;
}
u32 in2_time_ms(void) { return tick_count * 10; }
u8 mouse_read_buttons(void) { return 0; }
int seamless_mouse_poll(i16 *x, i16 *y)
{
    ++absolute_polls;
    *x = *y = sample;
    return 1;
}
u8 bus_mouse_read(u8 intr, i8 *dx, i8 *dy)
{
    check(intr == BUS_MOUSE_INT_OFF, "host mouse IRQ stays off");
    if (check_order) check(!(v86_pic_state(1) & (32u << 8)), "sample before IRQ");
    ++polls;
    *dx = motion; *dy = -motion;
    return 0xe0;
}
void v86_enter(const struct v86_context *ctx)
{
    check((v86_mouse_in(MOUSE_DATA) & 0xf0) == expected_buttons, "entry buttons");
}
static void event(u8 src, u16 type, i16 dx, u8 mask, u8 flags)
{
    InputEvent e = {.src = src, .generation = 1, .type = type, .x = dx,
                    .buttons = mask, .flags = flags};
    check(!input_capture(&e), "capture");
}
void _start(void)
{
    u32 host[V86I_GS + 1] = {0};
    struct v86_context ctx = {.ss = (u32)stack >> 4, .esp = sizeof stack};
    u32 vector;
    i16 x, y;
    mouse_mode_current = MOUSE_MODE_BUS;
    pointer_position(&x, &y);
    int initial_x = x;
    v86_session.open = v86_session.soft_input = 1;
    v86_mouse_reset();
    v86_pic_reset();
    event(1, INPUT_EVENT_MOVE, 4, 0, 0);
    event(1, INPUT_EVENT_BUTTON, 0, 1, 0);
    check(v86_mouse_in(MOUSE_DATA) == 0xf0, "before first run");
    expected_buttons = 0x70;
    v86_run_limit(&ctx, 100);
    event(2, INPUT_EVENT_BUTTON, 0, 1, 0);
    event(1, INPUT_EVENT_BUTTON, 0, 0, 0);
    event(2, INPUT_EVENT_MOVE, 2, 0, 0);
    event(1, INPUT_EVENT_MOVE, 5, 0, INPUT_EVENT_SEAMLESS);
    check(v86_mouse_in(MOUSE_DATA) == 0x72, "selected source and aggregate");
    pointer_position(&x, &y);
    check(!rings && x == initial_x, "relative position");
    event(2, INPUT_EVENT_BUTTON, 0, 0, 0);
    check((v86_mouse_in(MOUSE_DATA) & 0xf0) == 0xf0, "last release");
    event(2, INPUT_EVENT_BUTTON, 0, 1, 0);
    i32 total_x, total_y;
    mouse_ext_read(&total_x, &total_y);
    check(!total_x && !total_y, "host accumulator");
    v86_session.soft_input = 0;
    event(1, INPUT_EVENT_MOVE, 3, 0, 0);
    pointer_position(&x, &y);
    check(rings == 1 && x == initial_x + 3, "return position");

    v86_session.soft_input = 1;
    v86_session.mouse_started = 0;
    mouse_mode_current = MOUSE_MODE_SEAMLESS;
    mouse_hal_seamless_init();
    mouse_ext_mode(1);
    mouse_ext_sample(1, 1, 0, 0, 0);
    pointer_position(&x, &y);
    check(!x && !y, "seamless entry position");
    v86_session.soft_input = 0;
    motion = 9;
    mouse_ext_read(&total_x, &total_y);
    mouse_hal_guest_poll(0);
    mouse_ext_read(&total_x, &total_y);
    check(polls == 1 && !total_x && !total_y, "entry motion");
    v86_session.soft_input = 1;
    v86_mouse_reset();
    v86_run_limit(&ctx, 100);
    check(polls == 2 && v86_mouse_in(MOUSE_DATA) == 0x70, "seamless entry");
    motion = 0;
    for (int i = 0; i < 100; ++i) v86_reflect_irq(host, 0);
    check(polls == 102, "non-VM clock");
    check(!(v86_pic_state(1) & (32u << 8)), "disabled clock");
    motion = 3;
    sample = 3000;
    v86_mouse_out(MOUSE_CTRL, 0);
    u32 gp[V86F_GS + 1] = {0};
    gp[V86F_CS] = (u32)instructions >> 4;
    gp[V86F_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
    gp[V86F_EDX] = MOUSE_DATA;
    v86_session.active = 1;
    check(!v86_gp_handler(gp) && !v86_gp_handler(gp) && gp[V86F_EIP] == 2,
          "guest port reads");
    v86_session.active = 0;
    check(polls == 102 && !(v86_pic_state(1) & (32u << 8)), "same jiffy");
    check_order = 1;
    v86_reflect_irq(host, 0);
    check(polls == 103 && (v86_mouse_in(MOUSE_DATA) & 15) == 3
          && host[V86I_EIP] == 0, "non-VM sample");
    v86_mouse_out(MOUSE_CTRL, 0x40);
    check((v86_mouse_in(MOUSE_DATA) & 15) == (-3 & 15), "non-VM sample");
    v86_mouse_out(MOUSE_CTRL, 0);
    i16 dx, dy;
    u8 buttons;
    pc98_mouse_backend.snapshot(&dx, &dy, &buttons, &x, &y);
    check(!absolute_polls && !x && !y && !dx && !dy, "guest keeps host position");
    check_order = 0;
    check(v86_pic_candidate(&vector) < 0, "masked mouse");
    v86_pic_set_imr(1, 0);
    check(v86_pic_candidate(&vector) == 13, "pending mouse");
    v86_run_slice(&ctx);
    check(v86_pic_candidate(&vector) == 13 && !ctx.eip, "virtual IF");
    ctx.eflags = EFLAGS_IF | EFLAGS_VM;
    v86_run_slice(&ctx);
    check(ctx.eip == 7 && ctx.cs == 0x3000 && polls == 103, "slice IRQ13");
    v86_reflect_irq(host, 0);
    check(v86_pic_candidate(&vector) < 0, "mouse ISR");
    v86_mouse_out(MOUSE_CTRL, 0x10);
    v86_mouse_out(MOUSE_INTERVAL, 3);
    v86_pic_out(V86_PIC_S_CMD, 0x20);
    v86_pic_out(V86_PIC_M_CMD, 0x20);
    check(v86_pic_candidate(&vector) == 13, "mouse EOI");
    ctx.eflags |= EFLAGS_IF;
    v86_run_slice(&ctx);
    check(ctx.esp == sizeof stack - 12 && polls == 104, "delivery after EOI");
    v86_session.soft_input = 0;
    pc98_mouse_backend.snapshot(&dx, &dy, &buttons, &x, &y);
    check(absolute_polls == 1 && x == 58 && y == 36 && !dx && !dy, "seamless return");
    passed();
}
