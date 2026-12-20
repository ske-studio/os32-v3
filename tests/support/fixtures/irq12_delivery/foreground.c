/* Use the real exception decoder and teardown. The guest and saved mappings
 * belong to this process. The page table is host memory. Privileged operations and module pins are modeled. */
#include "sys/platform/pc98/legacy/v86_mem.h"
static u8 low_bytes[V86_REMAP_END];
/* The process owns the page directory at its native address. DOS physical
 * addresses address the modeled low memory, including physical page zero. */
static void *model_p2v(u32 address)
{
    return address < sizeof low_bytes ? (void *)(low_bytes + address) : (void *)(uptr)address;
}
#define P2V(address) model_p2v(address)
#define P2V_BOOT(address) model_p2v(address)
#include "sys/platform/pc98/legacy/v86_mem.c"
#include "kbd.h"
#include "legacy_guest.h"
#include "check.h"

__attribute__((section(".guest"), aligned(16)))
static const u8 guest_outs[16] = {0x6e, 0xf4};
struct kdebug kdebug;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
volatile u32 kctx_irq_depth, kctx_exc_depth, tick_count;
static unsigned mouse_restores, mouse_begins;
static int expected_exit;
void mouse_guest_begin(void) { ++mouse_begins; }
void mouse_guest_end(void) { ++mouse_restores; }
static unsigned resets, detaches, releases;
int v86_gp_handler(u32 *frame);

void paging_load_cr3(u32 pd) {}
static u32 pte0[PTE_COUNT], pd[PTE_COUNT];
static u32 *page_directory = pd, *page_tables[] = {pte0};
static int pg_enabled = 1, flushes;
u32 paging_current_cr3(void) { return (u32)pd; }
#define arch_mmu_flush_tlb() (++flushes)
static void set_page_noflush(u32 a, u32 phys, u32 flags) { pte0[a / PAGE_SIZE] = phys | flags; }
#include "sys/kern/mm/paging_lowmap.inc"
#include "sys/platform/pc98/legacy/lowmap.c"
#include "sys/platform/pc98/bios_snapshot.c"
#include "sys/platform/pc98/legacy/v86_call.c"
int platform_fm_native, platform_fm_guest;
int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *out) { __builtin_trap(); }
void kfree(void *ptr) {}
static u8 host_mailbox[MEM_AUTOPLAY_MAILBOX_SIZE];
static struct slice_memory storage;
void *kzalloc(u32 bytes) { return bytes == sizeof storage ? &storage : 0; }
int paging_set_page(u32 va, u32 pa, u32 flags)
{
    set_page_noflush(va, pa, flags);
    return 0;
}
int __wrap_v86_boot_prepare(const char *path, const char *second, struct v86_context *ctx)
{
    tss_iomap_select(1);
    tss_iomap_deny_all();
    tss_iomap_allow(0x187);
    for (u16 port = 0x188; port <= 0x18f; ++port)
        tss_iomap_allow(port);
    return 0;
}
void input_work_invalidate_locked(void) {}
void platform_fault_cell(u32 pos, u16 code, u8 attr) {}
void _stop(void) { check(0, "restore mapping"); }
void v86_io_reset_policy(void) { tss_iomap_deny_all(); ++resets; }
void v86_bios_detach_disk(void) { ++detaches; }
void gfx_v86_return(void) {}
void kselftest_audit_v86_return(void) {}
void v86_module_session_release(void)
{
    check(!kctx_exc_depth && !kctx_irq_depth && detaches == 1, "foreground release");
    ++releases;
}
int platform_irq_reserved(unsigned irq) { return 0; }
void irq_disable(unsigned irq) {}
u32 v86_io_in(u16 port, int size) { return 0; }
void v86_io_out(u16 port, int size, u32 value) {}
int v86_bios_is_hle(u32 vector) { return 0; }
void v86_bios_dispatch(u32 *frame, u32 vector) {}

int exec_setjmp(k_jmpbuf env) { return 0; }
void irq_enable(unsigned irq) {}
void v86_enter(const struct v86_context *ctx)
{
    if (expected_exit == V86_EXIT_HOTKEY) {
        v86_request_exit();
    } else if (expected_exit == V86_EXIT_TIMEOUT) {
        check(v86_tick_and_check_timeout(), "guest timeout");
    } else {
        u32 frame[V86F_SS + 1] = {0};
        frame[V86F_CS] = (u32)guest_outs >> 4;
        frame[V86F_EIP] = 1;
        check(v86_gp_handler(frame), "guest halt");
    }
}

static void check_restore(int suspend_first, int reason)
{
    mouse_restores = mouse_begins = 0;
    expected_exit = reason;
    resets = detaches = releases = flushes = 0;
    v86_session = (struct v86_session_state){0};
    u32 frame[V86F_SS + 1] = {0};
    frame[V86F_CS] = (u32)guest_outs >> 4;
    v86_session.open = v86_session.running = v86_session.active = 1;
    for (unsigned i = 0; i < V86_IDENT_MAP_N; ++i) {
        const struct v86_ident_ent *e = &v86_ident_map[i];
        for (u32 a = e->start; a < e->end; a += PAGE_SIZE)
            v86_session.low_pte[a / PAGE_SIZE] = e->teardown_flags;
    }
    lowmap_token = &v86_session.lowmap;
    lowmap_token->root = paging_current_cr3();
    lowmap_token->master_pde = lowmap_token->active_pde = 3;
    lowmap_token->saved_pte = v86_session.low_pte;
    lowmap_token->page_count = V86_GUEST_MAP_END / PAGE_SIZE;
    pd[0] = 7;
    pte0[0] = 7;
    struct soft_boot boot = {0};
    soft = &boot;
    mailbox = host_mailbox;
    low_bytes[99] = 87;
    v86_bios_save_real();
    low_bytes[99] = 41;
    host_mailbox[3] = 9;
    low_bytes[MEM_AUTOPLAY_MAILBOX_BASE + 3] = 7;
    check(!prepare_soft("guest", 0), "prepare soft session");
    check(!pte0[0] && pd[0] == 3 && flushes == 1, "suspend page table");
    check(low_bytes[99] == 87 && low_bytes[MEM_AUTOPLAY_MAILBOX_BASE + 3] == 9 &&
          kernel_tss.iomap_base == sizeof(kernel_tss) && !tss_iomap_is_allowed(0x187), "suspend host state");
    v86_session.active = 0;
    check(legacy_active(), "pump input owner");
    v86_pic_reset();
    v86_kbd_reset();
    u32 keyboard_frame[V86I_EFLAGS + 1] = {0}, vector;
    v86_pic_set_imr(0, 0xfd);
    check(!legacy_kbd_push(KEY_CTRL), "control make");
    v86_reflect_irq(keyboard_frame, 1);
    check(v86_pic_candidate(&vector) == 1 && v86_kbd_in(V86_KBD_DATA) == KEY_CTRL,
          "pump keyboard delivery");
    check(legacy_kbd_push(KEY_STOP), "control stop");
    legacy_request_exit();
    check(v86_session.soft_stop, "pump stop retained");
    low_bytes[MEM_AUTOPLAY_MAILBOX_BASE + 3] = 8;
    low_bytes[PAGE_SIZE - 1] = 45; /* Physical host write during the pump. */
    v86_mem_resume();
    check(pte0[0] == 7 && pd[0] == 7 && flushes == 2, "resume page table");
    check(!low_bytes[PAGE_SIZE - 1] && low_bytes[99] == 41 && low_bytes[MEM_AUTOPLAY_MAILBOX_BASE + 3] == 7 &&
          host_mailbox[3] == 8 && tss_iomap_is_allowed(0x187) &&
          kernel_tss.iomap_base == __builtin_offsetof(struct tss_entry, iomap), "resume DOS state");
    for (u16 port = 0x188; port <= 0x18f; port++)
        check(!tss_iomap_is_allowed(port), "guest FM port trap");
    v86_session.soft_stop = 0;
    if (reason == V86_EXIT_UNKNOWN_OP) {
        v86_session.active = 1;
        v86_session.mouse_started = 1;
        ++kctx_exc_depth;
        check(v86_gp_handler(frame) && v86_get_exit_reason() == reason &&
              !frame[V86F_EIP], "unsupported instruction");
        if (suspend_first) v86_mem_suspend();
        v86_session_end();
        check(mouse_restores == 1, "restore mouse on fault");
        check(!v86_session.mouse_started && v86_session.release_pending && !v86_session.open &&
              !v86_session.active && resets == 1 && !releases && !detaches, "defer release");
        --kctx_exc_depth;
    } else {
        check(v86_run_limit(0, 1) == reason && mouse_begins == 1, "guest exit reason");
        check(v86_session.mouse_started && !mouse_restores, "mouse held until teardown");
        v86_pic_reset();
        for (int i = 0; i < 100; i++) v86_reflect_irq(keyboard_frame, 0);
        check(!(v86_pic_state(1) & (32u << 8)), "no synthetic mouse IRQ");
        v86_reflect_irq(keyboard_frame, 13);
        v86_pic_set_imr(0, 0);
        v86_pic_set_imr(1, 0);
        check(v86_pic_candidate(&vector) == 13, "physical IRQ forwarded");
        v86_mem_teardown();
    }
    v86_session_end();
    v86_session_end();
    check(!v86_session.mouse_started && mouse_restores == 1, "restore mouse once");
    check(!v86_session.release_pending && resets == 1 && releases == 1 && detaches == 1,
          "foreground release once");
    check(!legacy_active() && !v86_session.soft_stop && !slice_mem, "session input release");
    check(!paging_lowmap_busy() && pd[0] == 3, "restored foreground PDE");
    for (unsigned i = 0; i < V86_GUEST_MAP_END / PAGE_SIZE; ++i)
        check(pte0[i] == v86_session.low_pte[i], "restored foreground PTE");
    for (unsigned i = 0; i < PAGE_SIZE; ++i)
        check(low_bytes[i] == v86_bios_real_lowmem()[i], "restored IVT and BDA");
    for (unsigned i = 0; i < sizeof host_mailbox; ++i)
        check(low_bytes[MEM_AUTOPLAY_MAILBOX_BASE + i] == host_mailbox[i], "restored foreground mailbox");
    check(host_mailbox[3] == 8, "latest host mailbox");
    for (unsigned i = 0; i <= TSS_IOMAP_SIZE; ++i)
        check(kernel_tss.iomap[i] == 255, "restored foreground port policy");
}

void _start(void)
{
    check_restore(0, V86_EXIT_HLT);
    check_restore(0, V86_EXIT_HOTKEY);
    check_restore(0, V86_EXIT_TIMEOUT);
    check_restore(0, V86_EXIT_UNKNOWN_OP);
    check_restore(1, V86_EXIT_UNKNOWN_OP);
    passed();
}
