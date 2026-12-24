#include "sys/platform/pc98/legacy/v86_pic.h"
#include "idt.h"
#ifdef CLOCK_GUEST
#include "vfs.h"
#include "v86_sound.h"
#include "machcfg_contract.h"
#endif
#include "sys/platform/pc98/legacy/v86_mem.h"
#include "sys/platform/pc98/legacy/v86.h"
#include "ksetjmp.h"
#include "appslot.h"
#include "redir_access.h"
#include "av_contract.h"
#include "v86_call.h"
#include "module.h"
#include "sys/dev/sound/fm/fm_module.c"
#include "opn_chip.h"
#include "no_pcm.h"

extern void fire_2(void), fire_12(void), fire_13(void);
volatile u32 kctx_irq_depth, tick_count;
unsigned vm, reflection, mouse, order, eoi, slave_mask = 255;
static unsigned slave_writes, master_writes;
static int fault_exit;
static unsigned requests;
struct v86_session_state v86_session;
int legacy_active(void) { return v86_session.active || v86_session.soft_input; }
void mouse_guest_begin(void) {}
u32 tss_get_esp0(void) { return 0x200000; }
void tss_set_esp0(u32 esp0) {}
int exec_setjmp(k_jmpbuf buf) { return 0; }
static void require(int ok, const char *message);
#ifdef CLOCK_GUEST
static int fault_location, mapped, allocated, stop_location;
int clock_device_failure;
static void *landing[5];
static void interrupted_boots(void);
static void physical_boot_probe(void);
static void fault_at(int point)
{
    if (point == fault_location) __builtin_longjmp(landing, 1);
}
void clock_foreground_fault(void) { fault_at(2); }
#endif
struct kdebug kdebug;
enum { IDLE, STATUS, STRING_OUT, RESUMED, WORD_IN };
static int fm_case, string_in_step, stop_on_suspend;
static volatile u8 string_in[4] __attribute__((section(".guestdata"), aligned(16)));
static struct v86_context resumed;
__attribute__((section(".guest"), aligned(16)))
static const u8 byte_out[32] = {0xec, 0xf3, 0x6e, 0xed, 0xf3, 0x6c};
int v86_bios_is_hle(u32 vector) { return 0; }
void v86_bios_dispatch(u32 *frame, u32 vector) {}
u32 v86_io_in(u16 port, int size) { if (port == V86_PIC_S_CMD) return v86_pic_in(port); require(0, "physical FM input"); return 255; }
void v86_io_out(u16 port, int size, u32 value)
{
    if (port == V86_PIC_S_CMD || port == V86_PIC_M_CMD || port == V86_PIC_S_DATA) v86_pic_out(port, value);
    else require(0, "FM port fell through");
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
int irq_exited;
int __wrap_v86_pic_candidate(u32 *vector)
{
    int irq = __real_v86_pic_candidate(vector);
    last_irq = irq;
    if (irq == 0) ++timer_deliveries;
    if (irq >= 0) *vector += (u32)guest_ivt / 4;
    return irq;
}
#ifdef CLOCK_GUEST
#include "clock_vm.inc"
#endif
void v86_enter(const struct v86_context *ctx)
{
#ifdef CLOCK_GUEST
    if (clock_mode) {
        if (stop_location == 1) { v86_request_exit(); return; }
        clock_vm_enter(ctx);
        return;
    }
#endif
    require(!forbid_entry, "refill timeout entered DOS");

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
    if (stop_on_suspend) {
        u32 gp[V86F_GS + 1] = {0};
        gp[V86F_DS] = gp[V86F_CS] = (u32)byte_out >> 4;
        gp[V86F_EIP] = gp[V86F_ECX] = 1; /* REP OUTSB */
        gp[V86F_EDX] = 0x188;
        require(!v86_gp_handler(gp) && v86_session.fm_count == 1, "queued stop write");
    }
    if (string_in_step) {
        u32 gp[V86F_GS + 1] = {0};
        gp[V86F_CS] = (u32)byte_out >> 4;
        gp[V86F_EIP] = 4;
        gp[V86F_ES] = (u32)string_in >> 4;
        gp[V86F_EDX] = 0x18a;
        gp[V86F_EFLAGS] = EFLAGS_VM | EFLAGS_IF | (1u << 10);
        gp[V86F_EDI] = gp[V86F_ECX] = 2;
        if (string_in_step == 2) {
            require(ctx->eip == 4 && ctx->edi == 1 && ctx->ecx == 1, "REP IN reply boundary");
            gp[V86F_EDI] = ctx->edi;
            gp[V86F_ECX] = ctx->ecx;
        }
        require(v86_gp_handler(gp), "REP IN element did not suspend");
        return;
    }
    if (fm_case && fm_case != RESUMED) {
        u32 gp[V86F_GS + 1] = {0};
        gp[V86F_CS] = (u32)byte_out >> 4;
        gp[V86F_DS] = (u32)byte_out >> 4;
        gp[V86F_EFLAGS] = EFLAGS_VM | EFLAGS_IF;
        gp[V86F_ESP] = sizeof guest_stack;
        gp[V86F_SS] = (u32)guest_stack >> 4;
        gp[V86F_EIP] = fm_case == STRING_OUT ? 1 : fm_case == WORD_IN ? 3 : 0;
        gp[V86F_EAX] = 0xbeef;
        gp[V86F_EDX] = fm_case == WORD_IN ? 0x187 : 0x188;
        gp[V86F_ECX] = 2;
        require(v86_gp_handler(gp), "FM element did not suspend");
        return;
    }
    if (fm_case == RESUMED) resumed = *ctx;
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
    if (irq == 13) require(eoi == 21, "mouse EOI before reflection");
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
static unsigned board_id, address, flags_ab, ctrl, irq29, fifo86, refills, opn_reads;
unsigned inp(unsigned port)
{
    if (port == OPNA_ID_PORT) return board_id;
    if (port == 0x188) return flags_ab;
    if (port == 0x18a) ++opn_reads;
    if (port == OPNA_BANK1_ADDR) return flags_ab | 8;
    return port == 10 ? slave_mask : 255;
}
void outp(unsigned port, unsigned value)
{
    if (port == OPNA_ID_PORT) board_id = value;
    if (port == 0x188) address = value;
    if (port == 0x18a && address == 0x27) {
        ctrl = value;
        flags_ab &= ~(value >> 4);
    }
    if (port == 0x18a && address == 0x29) irq29 = value;
    if (port == 0xa468) fifo86 = value;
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
static int heap_busy, opens;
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
static u8 fm_ram[0x40000] __attribute__((aligned(4096)));
#ifdef CLOCK_GUEST
static u8 state_pages[18 * 4096] __attribute__((aligned(4096)));
static int fail_ram;
static u8 pack_page[4096] __attribute__((aligned(4096)));
static unsigned pack_off, pack_fd, pack_reads;
enum pack_case { PACK_OK, PACK_ABSENT, PACK_INVALID, PACK_SHORT, PACK_NOMEM };
static enum pack_case pack_case;
static int pack_stop;
static const u8 pack_source[] = {
    'R','P','A','K',1,0,6,0,
#define DESC(n) n,0,0,0, 1,0,0,0, 0x44,0xac,0,0
    DESC(80),DESC(81),DESC(82),DESC(83),DESC(84),DESC(85),
    0x70,0x70,0x70,0x70,0x70,0x70
#undef DESC
};

int vfs_open(const char *path, int mode)
{
    require(cr3 == 0x4000 && mapped && !pack_fd && !mode, "rhythm open context");
    require(!__builtin_strcmp(path, "/sys/share/mucom88/rhythm.pak"), "rhythm pack path");
    if (pack_case == PACK_ABSENT) return -1;
    pack_fd = 1;
    pack_off = pack_reads = 0;
    return 91;
}
int vfs_fstat(int fd, OS32_Stat *st)
{
    require(fd == 91 && pack_fd, "pack fstat");
    st->st_size = sizeof pack_source;
    return 0;
}
int vfs_read_fd(int fd, void *buf, u32 bytes)
{
    require(fd == 91 && pack_fd && mapped && bytes <= 4096, "pack read context");
    require(!pack_stop || !pack_reads, "read after rhythm STOP");
    fault_at(3);
    ++pack_reads;
    if (pack_case == PACK_SHORT && pack_off) return 0;
    if (bytes > 13) bytes = 13;
    for (unsigned i = 0; i < bytes; ++i) ((u8 *)buf)[i] = pack_source[pack_off++];
    if (pack_case == PACK_INVALID && pack_reads == 1) ((u8 *)buf)[0] = 0;
    if (pack_stop) v86_sound_stop();
    return bytes;
}
void vfs_close(int fd)
{
    require(fd == 91 && pack_fd, "pack close once");
    pack_fd = 0;
}
#endif
u32 pgalloc_alloc_phys(u32 owner, int pages)
{
#ifdef CLOCK_GUEST
    if (pages == sizeof state_pages / 4096) {
        require(!allocated, "state allocation");
        allocated += pages;
        return (u32)state_pages;
    }
    if (pages == 1) {
        if (pack_case == PACK_NOMEM) return 0;
        ++allocated;
        return (u32)pack_page;
    }
    if (fail_ram) return 0;
    allocated += pages;
#endif
    require(pages == sizeof fm_ram / 4096, "ADPCM allocation");
    return (u32)fm_ram;
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int pages)
{
#ifdef CLOCK_GUEST
    require(allocated >= pages, "page release once");
    allocated -= pages;
    if (pfn == (u32)pack_page / 4096) {
        require(pages == 1, "pack release count");
        return 0;
    }
    if (pfn == (u32)state_pages / 4096) {
        require(!allocated && pages == sizeof state_pages / 4096, "state release");
        return 0;
    }
#endif
    require(pfn == (u32)fm_ram / 4096 && pages == sizeof fm_ram / 4096, "ADPCM release");
    return 0;
}
void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}
void *kmemset(void *p, int value, u32 bytes)
{
    for (u32 i = 0; i < bytes; ++i) ((u8 *)p)[i] = value;
    return p;
}
static u32 memory[2048];
void *kzalloc(u32 bytes)
{
    require(!heap_busy && bytes <= sizeof memory, "soft allocation");
    heap_busy = 1;
    for (unsigned i = 0; i < sizeof memory / sizeof *memory; ++i) memory[i] = 0;
    return memory;
}
void kfree(void *ptr)
{
    if (ptr == memory) {
        require(heap_busy, "session release once");
        heap_busy = 0;
    }
}
#ifdef CLOCK_GUEST
const struct machcfg *machcfg_get(void)
{
    static const struct machcfg cfg = {.snd_flags = SND2_DEV_FM_SOFT | SND2_DEV_SOFT_CPU};
    return &cfg;
}
#endif
int kapi_snd2_dev_info(u32 index, SND2_DevInfo *info)
{
    if (index) return -1;
    info->dev = 0;
    info->kind = SND2_KIND_PCM_OUT;
    info->flags = SND2_DEV_FM_SOFT | SND2_DEV_READY | SND2_DEV_SOFT_CPU;
    return 0;
}
int __wrap_v86_boot_prepare(const char *path, const char *second, struct v86_context *ctx)
{
    require(v86_call_pinned(), "guest preparation");
    require(cr3 == 0x4000 && !v86_session.open, "boot address space");
    ++opens;
    v86_pic_reset();
    v86_pic_set_imr(1, 0xff); /* Boot fixture has no sound ISR until the deadline test. */
    v86_session.open = 1;
#ifdef CLOCK_GUEST
    if (clock_mode) {
        require(path && path[0] == 'c' && (!second || second[0] == 's'), "staged paths");
        mapped = 1;
        clock_vm_prepare(ctx);
    }
#endif
    return 0;
}
/* The foreground pump keeps the guest low map for the whole session. */
struct boot_fm;
struct boot_fm *v86_sound_current(void);
int v86_mem_enable_slices(void)
{
    require(!v86_sound_current(), "foreground keeps the guest map");
    return 0;
}
void v86_mem_suspend(void)
{
    require(cr3 == 0x4000, "suspend master");
    require(!v86_sound_current(), "foreground keeps the guest map");
#ifdef CLOCK_GUEST
    mapped = 0;
#endif
    if (stop_on_suspend) v86_request_exit();
}
void v86_mem_resume(void)
{
    require(cr3 == 0x4000, "resume master");
    require(!v86_sound_current(), "foreground keeps the guest map");
#ifdef CLOCK_GUEST
    mapped = 1;
#endif
}
void v86_session_end(void) {
#ifdef CLOCK_GUEST
    mapped = 0;
#endif
    v86_session = (struct v86_session_state){0};
}
void tss_iomap_deny(u16 port) { require(port >= 0x188 && port <= 0x18f, "trap port"); }
static void soft_boots(void)
{
    V86_Begin b = {.size = sizeof b, .flags = 1, .path = "tone.fdi"};
    V86_Exit ex;
    u32 sid, last = 0;
    caller_slot.state = APP_STATE_RUNNING;
    caller_slot.parent = APP_ID_SHELL;
    caller_slot.as = &caller_as;
    v86_session.open = 0;
    slicing = 1;
    for (int scenario = IDLE; scenario <= WORD_IN; ++scenario) {
        if (scenario == RESUMED) continue;
        V86_RunIn in = {.size = sizeof in};
        require(!v86s_begin(&b, &sid) && sid != last && cr3 == 0x3000, "soft restart");
        require(v86s_begin(&b, &sid) == OS32_ERR_BUSY, "soft busy");
        v86_pic_set_imr(0, 0x7f);
        v86_pic_set_imr(1, 0xef);
        guest_ivt[2 * 0x14] = 0x14;
        guest_ivt[2 * 0x14 + 1] = 0x2200;
        fm_case = scenario;
        test_timer = 1;
        require(!v86s_run(sid, &in, &ex), "guest run");
        if (scenario == WORD_IN) {
            require(ex.reason == V86S_FAULT, "wide FM port fault");
        } else {
            if (scenario != IDLE) {
                require(ex.reason == V86S_IO && ex.port == 0x188 &&
                        ex.write == (scenario == STRING_OUT), "FM element");
                require(v86s_run(sid, &in, &ex) == OS32_ERR_INVAL, "missing reply");
                in.reply_valid = 1;
                in.value = 2;
            } else require(ex.reason == V86S_SLICE, "no IO slice");
            in.irq_edge = 2;
            if (scenario == IDLE) {
                v86_pic_set_imr(1, 0xff);
                forbid_entry = 1;
                require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_SLICE &&
                        (v86_pic_state(1) & (16u << 8)), "masked FM edge held across refill");
                forbid_entry = 0;
                v86_pic_set_imr(1, 0xef);
                in.irq_edge = 0;
            }
            fm_case = RESUMED;
            require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_SLICE, "slice return");
            require(resumed.cs == 0x2200 && resumed.eip == 0x14 &&
                    (v86_pic_state(1) >> 16) == 16, "sound before VM reentry");
            if (scenario == STATUS)
                require(resumed.eax == 0xbe02 && guest_stack[29] == 1, "retire byte in");
            if (scenario == STRING_OUT)
                require(resumed.ecx == 1 && resumed.esi == 1 && guest_stack[29] == 1,
                        "retire REP element");
            v86_pic_out(V86_PIC_S_CMD, 0x64);
            v86_pic_out(V86_PIC_M_CMD, 0x67);
            in.reply_valid = in.irq_edge = 0;
            fm_case = STRING_OUT;
            require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_IO, "uncommitted OUT");
            v86_session.soft_stop = 1;
            in.reply_valid = 1;
            require(!v86s_run(sid, &in, &ex) && ex.code == V86_EXIT_HOTKEY, "stop at pump");
        }
        require(!v86s_end(sid) && !heap_busy && cr3 == 0x3000 && !v86_call_pinned(),
                "end releases caller");
        last = sid;
    }
    V86_RunIn in = {.size = sizeof in};
    string_in[1] = string_in[2] = 0xff;
    string_in_step = 1;
    require(!v86s_begin(&b, &sid) && !v86s_run(sid, &in, &ex) &&
            ex.reason == V86S_IO && !ex.write && string_in[2] == 0xff, "REP IN pending");
    string_in_step = 2;
    in.reply_valid = 1;
    in.value = 0x31;
    require(!v86s_run(sid, &in, &ex) && ex.reason == V86S_IO &&
            string_in[2] == 0x31 && string_in[1] == 0xff, "REP IN first byte");
    v86_session.soft_stop = 1;
    in.value = 0x52;
    require(!v86s_run(sid, &in, &ex) && ex.code == V86_EXIT_HOTKEY &&
            string_in[1] == 0xff && !v86s_end(sid), "abort pending REP IN");
    string_in_step = 0;
    fm_case = IDLE;
#ifndef CLOCK_GUEST
    V86_BatchIn batch_in = {.run = {.size = sizeof(V86_RunIn)}};
    V86_Batch batch;
    require(!v86s_begin(&b, &sid), "batch stop begin");
    stop_on_suspend = 1;
    require(!v86s_run_batch(sid, &batch_in, &batch) && batch.exit.code == V86_EXIT_HOTKEY &&
            batch.exit.reason == V86S_END && !batch.count, "discard stopped batch");
    stop_on_suspend = 0;
    require(!v86s_end(sid) && !heap_busy, "batch stop release");
#endif
    test_timer = 0;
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
    require(mouse == 1 && eoi == 21 && reflection == 15, "mouse IRQ entry");
    order = 0;
    irq_dispatch(14);
    require(order == 3, "existing PCI registration");
}
static int service86(int no_timer)
{
    if (!(fifo86 & 0x20) || !(no_timer || (fifo86 & 0x10))) return IRQ_NONE;
    ++refills;
    fifo86 &= ~0x10;
    flags_ab |= 1; /* Timer A during the refill. */
    return IRQ_HANDLED;
}

static unsigned silences;
static void silence_ssg(void) { ++silences; }
const u32 *module_exports(struct module_handle handle)
{
    static const u32 exports;
    return &exports;
}
int res_owner_get(void) { return 1; }

static void shared86(void)
{
    struct opn_chip c = {.model = OPN_PROBE_OPNA, .shared = &board, .fifo_port = 0xa468};
    const SndChipBackend *be = &opn_chip_backend;
    SND2_RegW start_timer[] = {{.reg = 0x29, .val = 0x83}, {.reg = 0x27, .val = 0x8a}};
    SND2_RegW clear = {.reg = 0x27, .val = 0x20};
    candidate.initialize_board = opn_initialize_board;
    candidate.collect_timers = opn_collect_timers;
    candidate_valid = 1;
    boot_probe.native_model = OPN_PROBE_OPNA;
    boot_probe.fifo_port = 0xa468;
    boot_probe.irq12 = 1;
    board_id = 0x42;
    for (int first = 0; first < 2; ++first) {
        if (first) {
            require(!be->open(&c) && be->write(&c, start_timer, 2) == 2, "FM first");
#ifdef CLOCK_GUEST
            require(v86_boot2("busy", 0) == OS32_ERR_BUSY, "FM blocks boot");
#endif
            flags_ab = 2;
        } else {
            ctrl = irq29 = 255;
            flags_ab = 3;
        }
        require(!fm_pcm86_open(service86) && board_id == 0x43 && (slave_mask & 16) &&
                !platform_irq_reserved(12), "masked registration");
        require(!platform_fm_irq12_released(), "native reused absent");
        if (!first) require(ctrl == 0x30 && !irq29 && !opn_reads, "guest timer reset");
        fifo86 = 0xa0;
        fm_pcm86_ready();
        require(!(slave_mask & 16) && !flags_ab, "IRQ unmasked");
        if (first) require(ctrl == 0xaa && be->read(&c, 0, 1, 0) == 2, "pending B");
        if (!first)
            require(!be->open(&c) && be->write(&c, start_timer, 2) == 2, "PCM first");
        require(fifo86 == 0xa0, "active FIFO stopped");
        unsigned before = refills;
        flags_ab = 2;
        delivery(0, 0);
        require(!flags_ab && ctrl == 0xaa && irq29 == 0x80 && refills == before, "FM only");
        delivery(0, 0);
        require(!flags_ab && refills == before + 1, "IRQ12 without timer or FIFO flag");
        fifo86 |= 0x10;
        flags_ab = 2;
        delivery(0, 0);
        require(!flags_ab && refills == before + 2 && be->read(&c, 1, 1, 0) == 11,
                "simultaneous IRQ");
        if (first) fm_pcm86_close();
        require(board_id == 0x43 && be->read(&c, 0, 1, 0) == 3 &&
                be->write(&c, &clear, 1) == 1 && be->read(&c, 0, 1, 0) == 1, "saved flags");
        require(!be->quiet(&c) && !be->close(&c), "FM release");
        if (!first) {
            require(fifo86 == 0xa0 && board_id == 0x43, "active FIFO stopped");
            fm_pcm86_close();
        }
        require(board_id == 0x42 && !platform_fm_native && platform_irq_reserved(12) &&
                (slave_mask & 16), "final restore");
    }
    SND2_DevInfo info = {.kind = SND2_KIND_FM};
    int dev = snd2_chip_register(be, &c, &info);
    require(dev >= 0, "register native FM");
    snd2_refresh_fm_caps();
    SND2_ChipCaps caps;
    require(!snd2_chip_caps(dev, &caps, sizeof caps) && caps.dev == (u32)dev &&
            caps.chip == SND2_CHIP_OPNA, "refreshed FM identity");
    candidate.ssg_all_off = silence_ssg;
    ssg_v86_all_off(); /* guest entry */
    ssg_v86_all_off(); /* guest exit, before release */
    u32 handle;
    require(!platform_fm_native && !snd2_chip_dev_info(0, &info) &&
            !(info.flags & SND2_DEV_FAULTED) &&
            !snd2_chip_open(dev, &handle) && silences == 2, "native FM after V86");
    require(!snd2_chip_close(handle) && !snd2_chip_unregister(dev), "release native FM");
    boot_probe = (struct fm_probe_record){0};
    candidate_valid = 0;
}

void _start(void)
{
    shared86();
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
#ifdef CLOCK_GUEST
    physical_boot_probe();
#endif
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
#ifdef CLOCK_GUEST
    clock_mode = 1;
    const int modes[] = {0, 2, 1}; /* Keep the polling reference for interrupted boots. */
    for (unsigned i = 0; i < sizeof modes / sizeof *modes; ++i) {
        clock_polling = modes[i];
        for (unsigned variant = 0; variant < 2; ++variant) {
            for (int kernel = 0; kernel <= 1; ++kernel) {
                pack_case = (enum pack_case)(2 * i + variant);
                if (pack_case > PACK_NOMEM) pack_case = PACK_OK;
                compare_trace = kernel;
                trace_count = clock_irets = clock_demand = clock_traps = clock_ms = 0;
                require(clock_boot(22050, kernel) == V86_EXIT_HLT && clock_irets == (clock_polling == 2 ? 2 : END_IRQ), "clock guest completion");
                if (kernel) require(trace_count == reference_count, "guest trace length");
                else reference_count = trace_count;
            }
        }
    }
    interrupted_boots();
    clock_polling = 3;
    compare_trace = trace_count = clock_irets = clock_demand = clock_traps = clock_ms = 0;
    require(clock_boot(22050, 1) == V86_EXIT_HLT, "dual clock guest completion");
    clock_polling = 4;
    compare_trace = trace_count = clock_irets = clock_demand = clock_traps = clock_ms = 0;
    require(clock_boot(22050, 1) == V86_EXIT_HLT, "no ack clock guest completion");
#endif
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}

#ifdef CLOCK_GUEST
#include "v86_sound.h"
#include "os32_opna/opna.h"
void clock_check_level(void)
{
    struct boot_fm *fm = v86_sound_current();
    OS32_OpnaSnapshot snap;
    opna_clock_snapshot(fm->device.state, &snap);
    require(fm->device.irq_level == snap.irq, "current OPNA IRQ level");
}
static int checked_busy;
int __real_v86_sound_io(struct boot_fm *, u16, int, u8, u32 *);
int __wrap_v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *out)
{
    if (!checked_busy) {
        /* Listen to each rhythm key in a copy, preserving the guest clock. */
        static _Alignas(OPNA_STATE_ALIGN) u8 copy[OPNA_STATE_BYTES];
        for (unsigned voice = 0; voice < 6; ++voice) {
            __builtin_memcpy(copy, fm->device.state, sizeof copy);
            opna_write(copy, 0x11, 63);
            opna_write(copy, 0x18 + voice, 0xdf);
            opna_write(copy, 0x10, 1 << voice);
            u8 pcm[4];
            opna_render(copy, pcm, 1);
            require(!!(pcm[0] | pcm[1] | pcm[2] | pcm[3]) == (pack_case == PACK_OK),
                    "device rhythm key");
        }
        struct soft_opna second = {0};
        require(soft_opna_open(&second) == OS32_ERR_BUSY, "second OPNA open must return BUSY");
        soft_opna_release(&second);
        checked_busy = 1;
    }
    int edge = __real_v86_sound_io(fm, port, writing, data, out);
    clock_check_level();
    return edge;
}
#include "kapi_call.h"
#include "os32_kapi_slots.h"
static char mailbox_mem[MEM_AUTOPLAY_MAILBOX_SIZE], path_mem[2][OS32_MAX_PATH];
static unsigned path_count;
static const char *primary_disk, *second_disk;
void *kmalloc(u32 bytes)
{
    if (bytes == sizeof mailbox_mem) return mailbox_mem;
    require(bytes == OS32_MAX_PATH && path_count < 2, "boot path allocation");
    return path_mem[path_count++];
}
int arch_kapi_read_block(struct kapi_arg_source *src, unsigned first, unsigned n, struct kapi_values *v)
{
    v->value[0] = (u32)primary_disk;
    if (n == 2) v->value[1] = (u32)second_disk;
    return 1;
}
u32 arch_kapi_invoke(void *fn, const struct kapi_values *v, unsigned count)
{
    return count == 1 ? v86_boot((const char *)v->value[0])
                      : v86_boot2((const char *)v->value[0], (const char *)v->value[1]);
}
int copy_caller_cstr(const struct caller_access *c, const char *src, char *dst, u32 cap)
{
    for (unsigned i = 0; i < cap; ++i) if (!(dst[i] = src[i])) return 1;
    return 0;
}
int check_caller_write_range(const struct caller_access *c, void *p, u32 n) { return 0; }
int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 n) { return 0; }
extern int clock_stream_live;
int clock_abort_expected(void) { return stop_location == 1; }
int clock_close_stop(void)
{
    require(!mapped && !v86_session.soft_input, "host input before close");
    return stop_location == 2 && v86_sound_stop();
}
int clock_is_mapped(void) { return mapped; }
static int dispatch_boot(const char *path, const char *second, int both)
{
    u32 result = -1;
    checked_busy = 0;
    path_count = 0;
    primary_disk = path;
    second_disk = second;
    int handled = v86_call_dispatch(both ? KAPI_SLOT_V86_BOOT2 : KAPI_SLOT_V86_BOOT,
                                    0, 0, both ? 2 : 1, &result);
    require(handled == 1 && path_count == (unsigned)(1 + both), "public boot handled");
    return (int)result;
}
static int checked_boot(const char *path, const char *second, int both)
{
    require(v86_call_init(), "boot mailbox");
    cr3 = 0x3000;
    int rc = dispatch_boot(path, second, both);
    require(!v86_call_pinned() && !heap_busy && !allocated && !pack_fd && !mapped && !clock_stream_live &&
            !v86_sound_stop() && cr3 == 0x3000, "normal boot cleanup");
    return rc;
}
int kernel_clock_boot(void) { return checked_boot("clock.img", 0, 0); }
int clock_command_boot2(const char *path, const char *second)
{
    require(second && second[0] == 's', "command second disk");
    return checked_boot(path, second, 1);
}
int clock_level(void) { return v86_sound_current()->device.irq_level; }
int clock_dual_mode(void) { return clock_polling >= 3; }
int clock_partial_output(void) { return clock_polling == 2; }
int clock_command_mode(void) { return clock_polling == 1; }

static int physical_attempts;
static void physical_boot_probe(void)
{
    caller_slot.state = APP_STATE_RUNNING;
    caller_slot.parent = APP_ID_SHELL;
    caller_slot.as = &caller_as;
    require(kernel_clock_boot() == -1 && physical_attempts == 1, "physical boot uses direct path");
    require(!v86_call_pinned(), "failed boot released sound");
}

static void interrupted_boots(void)
{
    for (clock_device_failure = 1; clock_device_failure <= 4; ++clock_device_failure) {
        trace_count = clock_irets = clock_demand = clock_traps = clock_ms = 0;
        int expected = clock_device_failure == 2 ? OS32_ERR_BUSY : OS32_ERR_IO;
        require(clock_boot(22050, 1) == expected, "device error and reopen");
    }
    clock_device_failure = 0;
    fail_ram = 1;
    require(kernel_clock_boot() == OS32_ERR_NOSPC, "partial sound page allocation");
    fail_ram = 0;
    for (fault_location = 2; fault_location <= 3; ++fault_location) {
        if (!__builtin_setjmp(landing)) {
            clock_demand = 1;
            clock_traps = clock_irets = clock_ms = 0;
            dispatch_boot("clock.img", "second.img", 1);
            require(0, "missing exception");
        }
        require(mapped && v86_call_pinned() && (fault_location == 3 ? pack_fd && !clock_stream_live : clock_stream_live) &&
                allocated && cr3 == 0x4000, "exception ownership");
        v86_call_cleanup();
        v86_call_cleanup();
        require(!v86_call_pinned() && !allocated && !clock_stream_live && !mapped &&
                !heap_busy && !pack_fd && !v86_sound_stop() && cr3 == 0x3000, "exception release once");
    }
    fault_location = 0;
    pack_stop = 1;
    require(kernel_clock_boot() == V86_EXIT_HOTKEY && pack_reads == 1, "pack STOP");
    pack_stop = 0;
    for (stop_location = 1; stop_location <= 2; ++stop_location) {
        compare_trace = 1;
        trace_count = clock_irets = clock_demand = clock_traps = clock_ms = 0;
        require(clock_boot(22050, 1) == V86_EXIT_HOTKEY, "STOP returns five");
    }
    stop_location = 0;
}
#else
#include "v86_sound.h"
#include "machcfg_contract.h"
int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *out) { __builtin_trap(); }
void soft_opna_release(struct soft_opna *fm) { __builtin_trap(); }
#endif
#ifdef CLOCK_GUEST
int v86_bios_attach_disk(const char *path)
{
    require(v86_call_pinned(), "physical preparation");
    ++physical_attempts;
    return -1;
}
#endif
int opna_module_need(void) { return 0; }
