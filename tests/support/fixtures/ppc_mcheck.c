#include "fail.h"
#include "ppc_trap.h"
#include "ppc_oea.h"
#include "lan_boot.h"
#include "exec_arch.h"

static void *stop[5];
volatile u32 kctx_irq_depth;
u32 ppc_trap_msr(void) { return PPC_MSR_IR | PPC_MSR_DR; }
void ppc_trap_stop(void) { __builtin_longjmp(stop, 1); }
u32 ppc_irq_save(void) { return 0; }
void ppc_irq_restore(u32 flags) {}
void ppc_enable(void) {}
void exec_syscall_dispatch(struct arch_syscall *call) { FAIL("syscall"); }
void ppc_user_fault_kill(const struct ppc_frame *f) { FAIL("user-kill"); }
u32 ppc_root_current(void) { return 0; }
void ppc_trap_fatal_sink(const struct ppc_frame *f, u32 reason) { FAIL("sink"); }
int ppc_pd_lookup_read(u32 root, u32 va, int store, int user,
                       struct ppc_translation *out, ppc_pd_read_fn read_word, void *context)
{
    FAIL("lookup");
}

enum { LOAD = 0x100, RESUME = 0x120, TEA = 0x40000, MCP = 0x80000,
       SAVED = PPC_MSR_IR | PPC_MSR_DR | PPC_MSR_RI | PPC_MSR_ME, VALID = SAVED | TEA };

static void arm(void)
{
    FAIL_IF(!ppc_trap_onfault_pci_read(LOAD, 0x2000, 4, RESUME), "arm");
}

static void check(u32 pc, u32 status, int recover)
{
    struct ppc_frame f = {.vector = 0x200, .srr0 = pc, .srr1 = status};
    u32 before = ppc_pci_machine_checks();
    if (__builtin_setjmp(stop)) {
        FAIL_IF(recover, "recover");
        FAIL_IF(ppc_pci_machine_checks() != before, "fatal-count");
        return;
    }
    ppc_trap_dispatch(&f);
    FAIL_IF(!recover, "unexpected-return");
    FAIL_IF(f.srr0 != RESUME || f.srr1 != SAVED ||
            ppc_pci_machine_checks() != before + 1, "resume");
}

static u32 selected;
static int fail_clear;
int pm_fake_lane(u32 va, u32 width, int write, u32 *value)
{
    if (va == 0x2000) {
        if (selected == (1u << 11)) return 4;
        FAIL_IF(selected != (1u << 12), "next-slot");
        *value = 0x1234;
    } else if (write) {
        if (!*value && fail_clear) return 4;
        selected = *value;
    } else *value = selected;
    return 0;
}

void _start(void)
{
    check(LOAD, VALID, 0);
    arm();
    check(LOAD, VALID, 1);
    check(LOAD, VALID, 0);
    arm();
    check(RESUME - 4, VALID, 1);
    arm();
    check(LOAD, SAVED | MCP, 1);
    arm();
    check(LOAD, VALID | MCP, 1);
    FAIL_IF(!ppc_trap_onfault_transfer(LOAD, 0x2000, 0x2000, 4, 0, RESUME), "ordinary");
    check(LOAD, VALID, 0);
    FAIL_IF(!ppc_trap_onfault_transfer(LOAD, 0x2000, 0x2000, 4, 1, RESUME), "store");
    check(LOAD, VALID, 0);
    static const u32 rejected[] = {
        VALID & ~PPC_MSR_RI, SAVED, VALID | 0x20000, VALID | 0x10000, VALID | 0x20000000
    };
    for (unsigned i = 0; i < sizeof rejected / sizeof *rejected; i++) {
        arm();
        check(LOAD, rejected[i], 0);
    }
    arm();
    check(LOAD - 4, VALID, 0);
    arm();
    check(RESUME, VALID, 0);

    struct pm_bridge_state bridge = {.addr_va = 0x1000, .data_va = 0x2000};
    struct pm_pci pci = {.bridge = &bridge};
    u32 value;
    FAIL_IF(!pm_pci_read32(&pci, 11 << 11, 0, &value) || selected || bridge.busy, "clear");
    FAIL_IF(pm_pci_read32(&pci, 12 << 11, 0, &value) || value != 0x1234, "next");
    fail_clear = 1;
    FAIL_IF(!pm_pci_read32(&pci, 11 << 11, 0, &value) || !bridge.isolated, "isolate");
    FAIL_IF(!pm_pci_read32(&pci, 12 << 11, 0, &value), "isolated");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
