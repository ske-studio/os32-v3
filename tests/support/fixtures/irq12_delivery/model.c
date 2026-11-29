#include "sys/platform/pc98/legacy/v86_pic.h"
#include "idt.h"
#include "sys/platform/pc98/legacy/v86_mem.h"
#include "sys/platform/pc98/legacy/v86.h"
#include "ksetjmp.h"
#include "appslot.h"
#include "redir_access.h"
#include "av_contract.h"
#include "v86_call.h"
#include "module.h"
#include "sys/dev/sound/fm/fm_module.c"

extern void fire_2(void), fire_12(void), fire_13(void);
volatile u32 kctx_irq_depth, tick_count;
unsigned vm, reflection, mouse, order, eoi, slave_mask = 255;
static unsigned slave_writes, master_writes;
static int fault_exit;
static unsigned requests;
struct v86_session_state v86_session;
u32 tss_get_esp0(void) { return 0x200000; }
void tss_set_esp0(u32 esp0) {}
int exec_setjmp(k_jmpbuf buf) { return 0; }
static void require(int ok, const char *message);
struct kdebug kdebug;
static int write_tone, clock_error;
static unsigned long long now_us;
enum io_case { NORMAL, CLOCK_IN, CLOCK_OUT, WORD_IN, DWORD_OUT, BLOCKED, LATE_RETRY };
static enum io_case io_case;
static int retry_out;
__attribute__((section(".guest"), aligned(16)))
static const u8 byte_out[32] = {0xee, 0xec, 0xed, 0x66, 0xef};
int v86_bios_is_hle(u32 vector) { return 0; }
void v86_bios_dispatch(u32 *frame, u32 vector) {}
u32 v86_io_in(u16 port, int size) { require(0, "physical FM input"); return 255; }
void v86_io_out(u16 port, int size, u32 value) { require(0, "FM port fell through"); }
static void guest_write(u16 port, u8 value)
{
    u32 gp[V86F_GS + 1] = {0};
    gp[V86F_CS] = (u32)byte_out >> 4;
    gp[V86F_EAX] = value;
    gp[V86F_EDX] = port;
    require(!v86_gp_handler(gp) && gp[V86F_EIP] == 1, "retire byte out");
}
extern u32 entered[17];
extern void check_enter(const struct v86_context *ctx);
static int slicing;
int v86_tick_and_check_timeout(void);
void __real_v86_reflect_irq(u32 *frame, u32 irq);
static unsigned timer_deliveries;
static int masked_burst, last_irq;
int __real_v86_pic_candidate(u32 *vector);
static u16 guest_ivt[512] __attribute__((section(".guestdata"), aligned(16)));
static u16 guest_stack[32] __attribute__((section(".guestdata"), aligned(16)));
static unsigned monotonic_ms(void)
{
    struct { unsigned sec, ns; } ts;
    int rc;
    __asm__ volatile("int $0x80" : "=a"(rc) : "0"(265), "b"(1), "c"(&ts) : "memory");
    require(!rc, "host monotonic clock");
    return ts.sec * 1000 + ts.ns / 1000000;
}
static int test_timer, clock_run, check_resume_timer, timeout_irq, forbid_entry;
static int deadline_run;
static int deadline_enable;
int irq_exited;
int __wrap_v86_pic_candidate(u32 *vector)
{
    int irq = __real_v86_pic_candidate(vector);
    last_irq = irq;
    if (irq == 0) ++timer_deliveries;
    if (irq >= 0) *vector += (u32)guest_ivt / 4;
    return irq;
}
void v86_enter(const struct v86_context *ctx)
{
    require(!forbid_entry, "refill timeout entered DOS");

    if (deadline_run) {
        if (deadline_run == 1) {
            /* Both periods fit within one 100 Hz slice. */
            guest_write(0x188, 0x29);
            guest_write(0x18a, deadline_enable);
            guest_write(0x188, 0x24);
            guest_write(0x18a, 192);
            guest_write(0x188, 0x26);
            guest_write(0x18a, 240);
            guest_write(0x188, 0x27);
            guest_write(0x18a, 15);
        } else if (deadline_run == 2) {
            require(ctx->cs == 0x2200 && ctx->eip == 0x14 &&
                    (v86_pic_state(1) >> 16) == 16, deadline_enable == 3 ? "sound before VM reentry" : "A before VM reentry");
            u32 status[V86F_GS + 1] = {0};
            status[V86F_CS] = (u32)byte_out >> 4;
            status[V86F_EIP] = 1;
            status[V86F_EDX] = 0x188;
            require(!v86_gp_handler(status) && (status[V86F_EAX] & 3) == 3,
                    "both timer flags after slice");
            guest_write(0x188, 0x29);
            guest_write(0x18a, 0);
            v86_pic_out(V86_PIC_S_CMD, 0x64);
            v86_pic_out(V86_PIC_M_CMD, 0x67);
            require(!(v86_pic_state(1) & 0xff00), "disabled sound output");
            guest_write(0x18a, deadline_enable == 3 ? 2 : 1);
            require((v86_pic_state(1) & 0xff00) == 0x1000,
                    deadline_enable == 3 ? "late B enable" : "late A enable");
        }
        u32 frame[V86I_GS + 1] = {0};
        frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
        frame[V86I_SS] = (u32)guest_stack >> 4;
        frame[V86I_ESP] = sizeof guest_stack;
        ++tick_count;
        now_us += 10000;
        __real_v86_reflect_irq(frame, 0);
        require(v86_tick_and_check_timeout(), "missing deadline wake");
        return;
    }
    if (timeout_irq) {
        ++tick_count;
        vm = 1;
        irq_exited = eoi = 0;
        if (timeout_irq == 2) fire_2(); else fire_12();
        require(irq_exited && eoi == (timeout_irq == 2 ? 1u : 21u),
                "pending timer returned to DOS");
        return;
    }
    if (check_resume_timer) {
        require(ctx->eip == 0x123 && ctx->cs == 0x2000 && ctx->esp == 58 &&
                ctx->eflags == EFLAGS_VM && guest_stack[29] == 0x456 &&
                guest_stack[30] == 0x2100 && guest_stack[31] == EFLAGS_IF,
                "foreground timer frame");
        check_resume_timer = 0;
    }
    if (io_case != NORMAL) {
        u32 gp[V86F_GS + 1] = {0};
        unsigned ip = io_case == CLOCK_IN ? 1 : io_case == WORD_IN ? 2 :
                      io_case == DWORD_OUT ? 3 : 0;
        gp[V86F_CS] = (u32)byte_out >> 4;
        gp[V86F_EIP] = ip;
        gp[V86F_EAX] = 0x87654321;
        gp[V86F_EDX] = io_case == WORD_IN ? 0x187 : 0x18a;
        if (retry_out) now_us += 8;
        else if (io_case >= BLOCKED)
            for (unsigned i = 0; i < SND2_FMQ_LEN; ++i) guest_write(0x18a, 0);
        clock_error = io_case == CLOCK_IN || io_case == CLOCK_OUT;
        require(v86_gp_handler(gp) && gp[V86F_EIP] == ip &&
                gp[V86F_EAX] == 0x87654321, "fault retired I/O");
        clock_error = 0;
        return;
    }
    if (write_tone) {
        write_tone = 0;
        /* Start A just before the absolute clock carries into its high word. */
        guest_write(0x188, 0x27);
        guest_write(0x18a, 5);
        now_us += 12;
        u32 status[V86F_GS + 1] = {0};
        status[V86F_CS] = (u32)byte_out >> 4;
        status[V86F_EIP] = 1;
        status[V86F_EDX] = 0x188;
        require(!v86_gp_handler(status) && !status[V86F_EAX], "clock carry");
        now_us += 18462;
        status[V86F_EIP] = 1;
        require(!v86_gp_handler(status) && status[V86F_EAX] == 1, "clock carry");
        guest_write(0x188, 0x28);
        u32 gp[V86F_GS + 1] = {0};
        gp[V86F_CS] = (u32)byte_out >> 4;
        gp[V86F_EIP] = 1;
        gp[V86F_EAX] = 0xff00;
        gp[V86F_EDX] = 0x18a;
        require(!v86_gp_handler(gp) && gp[V86F_EIP] == 2 && gp[V86F_EAX] == 0xff28,
                "retire byte in");
        guest_write(0x18a, 0x10);
        guest_write(0x18a, 0);
    }
    if (slicing) {
        u32 frame[V86I_GS + 1];
        for (unsigned i = 0; i <= V86I_GS; ++i) frame[i] = 0x100 + i;
        frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
        if (test_timer) {
            frame[V86I_SS] = (u32)guest_stack >> 4;
            frame[V86I_ESP] = sizeof guest_stack;
        }
        if (masked_burst) {
            tick_count += 100;
            __real_v86_reflect_irq(frame, 0);
            require(last_irq < 0, "masked IRQ0 delivered");
            v86_pic_request(1);
            v86_pic_request(12);
            v86_pic_set_imr(0, 0x7c);
            v86_pic_set_imr(1, 0xef);
            unsigned timers = 0;
            do {
                frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
                frame[V86I_ESP] = sizeof guest_stack;
                __real_v86_reflect_irq(frame, 0);
                v86_pic_out(0, 0x20);
                if (last_irq == 0) ++timers;
                require(timers <= 10, "bounded IRQ0 backlog");
            } while (last_irq == 0);
            require(last_irq == 1, "pending keyboard after mask");
            frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
            frame[V86I_ESP] = sizeof guest_stack;
            __real_v86_reflect_irq(frame, 0);
            require(last_irq == 12, "pending sound after mask");
            require(tick_count - v86_session.soft_jiffy - v86_session.ticks >= 90,
                    "masked IRQ0 debt discarded");
            v86_pic_out(8, 0x20);
            v86_pic_out(0, 0x20);
            for (unsigned jiffy = 0; jiffy < 10; ++jiffy) {
                ++tick_count;
                for (unsigned ms = 0; ms < 10; ++ms) {
                    frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
                    frame[V86I_ESP] = sizeof guest_stack;
                    require(!v86_refill_timer_irq(frame), "IRQ0 catch-up timeout");
                    v86_pic_out(0, 0x20);
                }
            }
            require(v86_session.ticks == tick_count - v86_session.soft_jiffy,
                    "masked IRQ0 debt not delivered");
        }
        if (clock_run) {
            /* Execute each timer handler (EOI, IRET), then spin in DOS until
             * the next 1-ms hardware interrupt. Only the 10th ends a slice. */
            for (unsigned ms = 1; ms < 10; ++ms) {
                v86_pic_out(0, 0x20);
                frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
                frame[V86I_ESP] = sizeof guest_stack;
                require(!v86_refill_timer_irq(frame), "intermediate PIT");
            }
            v86_pic_out(0, 0x20);
            frame[V86I_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
            frame[V86I_ESP] = sizeof guest_stack;
            ++tick_count;
        }
        __real_v86_reflect_irq(frame, 0);
        require(v86_tick_and_check_timeout(), "timer return");
    }
    if (fault_exit) v86_runtime_end();
}
void kprintf(u8 attr, const char *fmt, ...) {}
void input_work_invalidate_locked(void) {}
void mouse_irq_handler(void) { ++mouse; }
void __wrap_v86_reflect_irq(u32 *frame, u32 irq)
{
    ++requests;
    if (vm) reflection += irq;
    if (timeout_irq) {
        u32 guest[V86I_GS + 1] = {0};
        guest[V86I_EFLAGS] = frame[V86I_EFLAGS] | EFLAGS_IF;
        guest[V86I_ESP] = sizeof guest_stack;
        guest[V86I_SS] = (u32)guest_stack >> 4;
        __real_v86_reflect_irq(guest, irq);
    }
}
unsigned inp(unsigned port) { return port == 10 ? slave_mask : 255; }
void outp(unsigned port, unsigned value)
{
    if (port == 10) {
        ++slave_writes;
        slave_mask = value;
    }
    if (port == 2) ++master_writes;
    if ((port == 8 || port == 0) && value == 32)
        eoi = eoi * 10 + (port == 8 ? 2 : 1);
}
static void require(int ok, const char *message)
{
    if (ok) return;
    unsigned length = 0;
    while (message[length]) ++length;
    __asm__ volatile("int $0x80" :: "a"(4), "b"(2), "c"(message), "d"(length) : "memory");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(1));
    __builtin_unreachable();
}
static u32 cr3 = 0x3000;
static int heap_busy, opens, suspends, resumes, polling_refill;
static AppSlot caller_slot;
static struct addrspace caller_as;
volatile int ring3_in_syscall = 1, ring3_wm_depth;
int con_sink_is_enabled(void) { return 0; }
int appslot_cur(void) { return APP_ID_MIN; }
AppSlot *appslot_get(int id) { return id == APP_ID_MIN ? &caller_slot : 0; }
u32 paging_live_addrspaces(void) { return 1; }
u32 paging_current_cr3(void) { return cr3; }
u32 paging_kernel_pd_phys(void) { return 0x4000; }
void paging_load_cr3(u32 value) { cr3 = value; }
int caller_access_get_user(struct caller_access *c)
{
    *c = (struct caller_access){.as = &caller_as, .app_id = APP_ID_MIN, .generation = 1};
    return 1;
}
void *kzalloc(u32 bytes)
{
    static u32 memory[2048];
    require(!heap_busy && bytes <= sizeof memory, "soft allocation");
    heap_busy = 1;
    for (unsigned i = 0; i < sizeof memory / sizeof *memory; ++i) memory[i] = 0;
    return memory;
}
void kfree(void *ptr) { heap_busy = 0; }
int kapi_snd2_dev_info(u32 index, SND2_DevInfo *info)
{
    if (index) return -1;
    info->kind = SND2_KIND_PCM_OUT;
    info->flags = SND2_DEV_READY | SND2_DEV_SOFT_CPU;
    return 0;
}
int __wrap_v86_boot_prepare(const char *path, const char *second, struct v86_context *ctx)
{
    require(cr3 == 0x4000 && !v86_session.open, "boot address space");
    ++opens;
    v86_pic_reset();
    v86_pic_set_imr(1, 0xff); /* Boot fixture has no sound ISR until the deadline test. */
    v86_session.open = 1;
    return 0;
}
int v86_mem_enable_slices(void) { return 0; }
void v86_mem_suspend(void) { require(cr3 == 0x4000, "suspend master"); ++suspends; }
void v86_mem_resume(void)
{
    require(!polling_refill, "refill poll entered DOS");
    require(cr3 == 0x4000, "resume master");
    ++resumes;
}
void v86_session_end(void) { v86_session = (struct v86_session_state){0}; }
void tss_iomap_deny(u16 port) { require(port >= 0x188 && port <= 0x18f, "trap port"); }
int sys_time_now(u32 *lo, u32 *hi)
{
    if (clock_error) return -1;
    *lo = ++now_us;
    *hi = now_us >> 32;
    return 0;
}

static void soft_boots(void)
{
    V86_Begin b = {.size = sizeof b, .flags = 1, .path = "tone.fdi"};
    V86_RunIn in = {.size = sizeof in, .slice_ms = 10};
    V86_Exit ex;
    SND2_FmEv ev[3];
    u32 sid, last = 0, seq;
    caller_slot.state = APP_STATE_RUNNING;
    caller_slot.parent = APP_ID_SHELL;
    caller_slot.as = &caller_as;
    v86_session.open = 0;
    slicing = 1;
    for (unsigned i = 0; i < 2; ++i) {
        now_us = (((now_us >> 32) + 1) << 32) - 12;
        require(!v86s_begin(&b, &sid) && sid != last && cr3 == 0x3000, "soft restart");
        require(v86s_begin(&b, &sid) == OS32_ERR_BUSY, "soft busy");
        write_tone = 1;
        require(!v86s_run(sid, &in, &ex) && ex.reason == 1 && cr3 == 0x3000, "slice return");
        require(v86s_fm_drain(sid, ev, 3, &seq) == 3 && seq == 3 &&
                ev[1].reg == 0x28 && ev[1].val == 0x10 && ev[1].seq == 2 &&
                ev[2].reg == 0x28 && !ev[2].val && ev[2].seq == 3, "key off sequence");
        ++tick_count;
        require(!v86s_run(sid, &in, &ex) && ex.reason == 1 &&
                v86s_fm_drain(sid, ev, 2, &seq) == 0, "empty slice");
        in.slice_ms = 0;
        polling_refill = 1;
        require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_SLICE, "refill poll result");
        v86_session.soft_stop = 1;
        require(!v86s_run(sid, &in, &ex) && ex.reason == 4 && ex.code == V86_EXIT_HOTKEY,
                "stop at pump");
        require(!v86s_end(sid) && !heap_busy && cr3 == 0x3000 &&
                !v86_call_pinned(), "end releases caller");
        polling_refill = 0;
        in.slice_ms = 10;
        last = sid;
    }
    require(opens == 2 && suspends == 6 && resumes == 4, "repeat boundaries");
    /* Repeat with only A routed to IRQ12 while both timers expire. */
    for (deadline_enable = 3; deadline_enable > 0; deadline_enable -= 2) {
        require(!v86s_begin(&b, &sid), "deadline session");
        v86_pic_reset();
        v86_pic_set_imr(0, 0x7f);
        v86_pic_set_imr(1, 0xef);
        guest_ivt[2 * 0x14] = 0x14;
        guest_ivt[2 * 0x14 + 1] = 0x2200;
        deadline_run = 1;
        require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_SLICE, "deadline slice");
        require(!(v86_pic_state(1) & 0xffff00), "premature deadline");
        deadline_run = 2;
        require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_SLICE, "deadline resume");
        deadline_run = 0;
        require(!v86s_end(sid), "deadline session end");
    }
    v86_pic_reset();
    for (io_case = CLOCK_IN; io_case <= LATE_RETRY; ++io_case) {
        require(!v86s_begin(&b, &sid), "I/O test begin");
        in.slice_ms = 10;
        require(!v86s_run(sid, &in, &ex), "I/O test run");
        if (io_case >= BLOCKED) {
            require(ex.reason == V86S_FIFO, "full session retry");
            in.slice_ms = 0;
            now_us += 17415;
            require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_SLICE, "one pump window");
            if (io_case == LATE_RETRY) {
                require(v86s_fm_drain(sid, ev, 1, &seq) == 1, "release retry slot");
                now_us += 17407;
                retry_out = 1;
                in.slice_ms = 10;
            } else now_us += 17415;
            require(!v86s_run(sid, &in, &ex) && ex.code == V86_EXIT_TIMEOUT,
                    "overload session timeout");
        } else {
            require(ex.code == V86_EXIT_FAULT && !ex.fifo_n, "fault committed I/O");
        }
        require(ex.reason == V86S_FAULT && v86s_run(sid, &in, &ex) == OS32_ERR_INVAL &&
                !v86s_end(sid), "fault session end");
    }
}
static int handler(unsigned irq, void *arg)
{
    order = order * 10 + (unsigned)arg;
    return IRQ_NONE;
}
static void delivery(unsigned expected, unsigned guest)
{
    order = eoi = reflection = 0;
    fire_12();
    require(order == expected, "shared order or remaining handler");
    require(eoi == 21, "physical EOI");
    require(reflection == guest, "guest reflection");
}
static void session(unsigned expected_slave_writes)
{
    v86_session.open = 1;
    for (fault_exit = 0; fault_exit <= 1; ++fault_exit) {
        slave_writes = master_writes = 0;
        v86_run_limit(0, 1);
        require(slave_writes == expected_slave_writes, "session sound mask");
        require(master_writes == 2 && !v86_session.running, "session VSYNC mask");
    }
}
static void fixed_lines(void)
{
    eoi = reflection = mouse = 0;
    fire_2();
    require(reflection == 2 && eoi == 1, "VSYNC");
    eoi = 0;
    fire_13();
    require(mouse == 1 && eoi == 21, "mouse");
    order = 0;
    irq_dispatch(14);
    require(order == 3, "existing PCI registration");
}
void _start(void)
{
    vm = 1;
    require(!irq_register(14, handler, (void *)3, IRQ_F_SHARED), "PCI registration");
    delivery(0, 12);
    vm = 0;
    requests = 0;
    delivery(0, 0);
    require(requests == 1, "non-VM request");
    vm = 1;
    boot_probe.complete = boot_probe.contained = 1;
    for (unsigned bank = 0; bank < 2; ++bank) {
        boot_probe.bank[bank].model = OPN_PROBE_ABSENT;
        for (unsigned model = 0; model <= OPN_PROBE_PRESENT; ++model) {
            if (model == OPN_PROBE_ABSENT) continue;
            boot_probe.bank[1 - bank].model = model;
            publish_probe_irq_policy();
            require(irq_dyn_index(12) < 0, "legacy topology");
            V86_Begin b = {.size = sizeof b, .flags = V86S_FM_SOFT, .path = "tone.fdi"};
            u32 sid;
            require(v86s_begin(&b, &sid) == OS32_ERR_NOSYS && !heap_busy && !opens,
                    "physical or unknown probe");
            delivery(0, 12);
        }
    }
    fixed_lines();
    v86_pic_reset();
    struct v86_context ctx = {0};
    v86_session.open = slicing = 1;
    require(v86_run_slice(&ctx) == V86_EXIT_SLICE, "slice exit");
    require(ctx.eip == 0x108 && ctx.cs == 0x109 && ctx.esp == 0x10b &&
            ctx.ss == 0x10c && ctx.eflags == (EFLAGS_VM | EFLAGS_IF) &&
            ctx.es == 0x10d && ctx.ds == 0x10e && ctx.fs == 0x10f && ctx.gs == 0x110 &&
            ctx.edi == 0x100 && ctx.esi == 0x101 && ctx.ebp == 0x102 &&
            ctx.ebx == 0x104 && ctx.edx == 0x105 && ctx.ecx == 0x106 &&
            ctx.eax == 0x107, "slice register frame");
    check_enter(&ctx);
    for (unsigned i = 0; i < 17; ++i) {
        if (i == V86F_ESP_DUMMY) continue;
        require(entered[i] == (i == V86I_EFLAGS ? EFLAGS_VM | EFLAGS_IF : 0x100 + i),
                "resume register frame");
    }
    require(!v86_session.ticks, "masked timer counted");
    test_timer = 1;
    v86_session.soft_input = 1;
    v86_pic_set_imr(0, 0xfe);
    guest_ivt[2 * 8] = 0x123;
    guest_ivt[2 * 8 + 1] = 0x2000;
    /* Each 100-ms interval spends 90 ms refilling and 10 ms in DOS.
     * Count the actual PIC candidates, including across jiffy wrap. */
    tick_count = v86_session.soft_jiffy = 0xfffffff0u;
    clock_run = 1;
    unsigned start = monotonic_ms();
    unsigned elapsed;
    unsigned before = timer_deliveries;
    unsigned base = tick_count;
    do {
        do elapsed = monotonic_ms() - start; while (elapsed / 10 < tick_count - base + 5);
        /* The final jiffy arrives in DOS. All earlier jiffies elapsed in the pump. */
        tick_count = base + elapsed / 10 - 1;
        ctx.eflags = EFLAGS_VM | EFLAGS_IF;
        ctx.ss = (u32)guest_stack >> 4;
        ctx.esp = sizeof guest_stack;
        require(v86_run_slice(&ctx) == V86_EXIT_SLICE, "host timed slice");
        v86_pic_out(0, 0x20);
    } while (elapsed < 1000);
    require(timer_deliveries - before + 1 >= elapsed / 10 &&
            timer_deliveries - before <= elapsed / 10 + 1, "host elapsed IRQ0 rate");
    before = timer_deliveries;
    for (unsigned burst = 0; burst < 10; ++burst) {
        tick_count += 9;
        ctx.eflags = EFLAGS_VM | EFLAGS_IF;
        ctx.ss = (u32)guest_stack >> 4;
        ctx.esp = sizeof guest_stack;
        ctx.eip = 0x456;
        ctx.cs = 0x2100;
        check_resume_timer = 1;
        require(v86_run_slice(&ctx) == V86_EXIT_SLICE, "clock slice");
        v86_pic_out(0, 0x20);
    }
    require(timer_deliveries - before == 100, "100 IRQ0 per simulated second");
    clock_run = 0;
    masked_burst = 1;
    v86_pic_set_imr(0, 0xff);
    ctx.eflags = EFLAGS_VM | EFLAGS_IF;
    require(v86_run_slice(&ctx) == V86_EXIT_SLICE, "masked burst slice");
    masked_burst = 0;
    for (unsigned i = 0; i < 3; ++i) {
        tick_count = v86_session.soft_jiffy + V86_TICK_LIMIT - (i != 0);
        forbid_entry = i == 0;
        timeout_irq = i == 1 ? 2 : i == 2 ? 12 : 0;
        ctx.eflags = EFLAGS_VM;
        require(v86_run_slice(&ctx) == V86_EXIT_TIMEOUT, "masked timeout");
        forbid_entry = 0;
    }
    timeout_irq = 0;
    v86_pic_reset();
    v86_session.soft_input = test_timer = 0;
    slicing = 0;
    session(2);
    boot_probe.bank[0].model = boot_probe.bank[1].model = OPN_PROBE_ABSENT;
    publish_probe_irq_policy();
    require(slave_mask & 16, "initial IRQ12 mask");
    require(irq_dyn_index(12) >= 0, "both absent topology");
    fixed_lines();
    session(0);
    delivery(0, 0);
    for (unsigned first = 1; first <= 2; ++first) {
        unsigned second = 3 - first;
        require(!irq_register(12, handler, (void *)first, IRQ_F_SHARED), "first register");
        require(!irq_register(12, handler, (void *)second, IRQ_F_SHARED), "second register");
        session(0);
        delivery(first * 10 + second, 0);
        require(!irq_unregister(12, handler, (void *)first), "first unregister");
        require(!(slave_mask & 16), "remaining handler masked");
        delivery(second, 0);
        require(!irq_unregister(12, handler, (void *)second), "second unregister");
        require(slave_mask & 16, "empty line unmasked");
        delivery(0, 0);
    }
    soft_boots();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
