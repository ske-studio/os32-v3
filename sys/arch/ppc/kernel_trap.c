#include "platform_trap_sink.h"
/* MPC7450UM 4.6.3 table 4-10, 4.6.4; OpenBSD powerpc/trap.c:266-299
 * (spill precedes ordinary fault; consume onfault before returning).
 * No demand paging, x86 frame handlers, or implicit platform dependencies. */
#include "arch_io.h"
#include "ppc_trap.h"
#include "ppc_hpt.h"
#include "exec_arch.h"
#include "sys/kern/irq/irq.h"

static void (*resident_fault)(struct ppc_frame *);

void ppc_trap_set_resident_fault(void (*handler)(struct ppc_frame *))
{
    resident_fault = handler;
}
static void (*external_handler)(struct ppc_frame *);
static void (*dec_handler)(struct ppc_frame *);
static ppc_pd_read_fn table_reader;
static void *table_context;
static int fatal_ready;
enum { PROBE_TRANSFER = 2 };
static struct {
    u32 pc, va, reason, resume, last, width;
    int active, data, store, pci;
} probe;
#ifdef PPC_TRAP_HOST_TEST
u32 ppc_trap_msr(void);
void ppc_trap_stop(void) __attribute__((noreturn));
#else
static u32 ppc_trap_msr(void)
{
    u32 value;
    __asm__ volatile("mfmsr %0" : "=r"(value));
    return value;
}
static void ppc_trap_stop(void) __attribute__((noreturn, noinline));
static void ppc_trap_stop(void)
{
    for (;;) __asm__ volatile("b ." : : : "memory");
}
#endif
void ppc_trap_set_handler(u32 vector, void (*handler)(struct ppc_frame *))
{
    if (vector == 0x500) external_handler = handler;
    if (vector == PPC_VECTOR_DEC) dec_handler = handler;
}
void ppc_trap_set_reader(ppc_pd_read_fn reader, void *context)
{
    table_reader = reader;
    table_context = context;
}
void ppc_trap_set_fatal_ready(int ready) { fatal_ready = !!ready; }
void ppc_trap_onfault_clear(void) { probe.active = 0; }
int ppc_trap_onfault(u32 pc, u32 va, u32 reason, u32 resume)
{
    if (probe.active || ((pc | resume) & 3) ||
        (reason != PPC_TRAP_DSI_MISS && reason != PPC_TRAP_DSI_PROTECT &&
         reason != PPC_TRAP_DSI_IO && reason != PPC_TRAP_ISI &&
         reason != PPC_TRAP_ISI_PROTECT && reason != PPC_TRAP_ISI_NOEXEC)) return 0;
    probe.pc = pc; probe.va = va; probe.reason = reason; probe.resume = resume;
    probe.data = 0;
    probe.pci = 0;
    probe.active = 1;
    return 1;
}
int ppc_trap_onfault_data(u32 pc, u32 va, u32 resume)
{
    if (probe.active || ((pc | resume) & 3)) return 0;
    probe.pc = pc; probe.va = va; probe.resume = resume;
    probe.data = 1;
    probe.pci = 0;
    probe.active = 1;
    return 1;
}
int ppc_trap_onfault_transfer(u32 pc, u32 first, u32 last, u32 width,
                              int store, u32 resume)
{
    if ((width != 1 && width != 2 && width != 4) || last < first ||
        ((first | last) & (width - 1)) || (ppc_trap_msr() & PPC_MSR_EE) ||
        !ppc_trap_onfault_data(pc, first, resume))
        return 0;
    probe.last = last;
    probe.width = width;
    probe.store = !!store;
    probe.data = PROBE_TRANSFER;
    return 1;
}

int ppc_trap_onfault_pci_read(u32 pc, u32 va, u32 width, u32 resume)
{
    if (!ppc_trap_onfault_transfer(pc, va, va, width, 0, resume)) return 0;
    probe.pci = 1;
    return 1;
}

static u32 pci_machine_checks;
u32 ppc_pci_machine_checks(void) { return pci_machine_checks; }

static int probe_address_matches(const struct ppc_frame *f)
{
    if (probe.data != PROBE_TRANSFER)
        return (f->vector == PPC_VECTOR_ISI ? f->srr0 : f->dar) == probe.va;
    return f->vector == PPC_VECTOR_DSI && f->dar >= probe.va &&
           f->dar <= probe.last && !((f->dar - probe.va) & (probe.width - 1)) &&
           !!(f->dsisr & PPC_DSISR_STORE) == probe.store;
}
static u32 fault_reason(const struct ppc_frame *f)
{
    struct ppc_translation t;
    u32 va = f->vector == PPC_VECTOR_ISI ? f->srr0 : f->dar;
    /* DR=1: use the explicitly registered mapped reader, never pd_read_real. */
    if (!table_reader || !ppc_root_current()) return PPC_TRAP_UNKNOWN;
    int mapped = ppc_pd_lookup_read(ppc_root_current(), va,
                           f->vector == PPC_VECTOR_DSI && !!(f->dsisr & PPC_DSISR_STORE),
                           0, &t, table_reader, table_context);
    if (f->vector == PPC_VECTOR_ISI) {
        u32 cause = f->srr1 & 0x78000000;
        if (cause == PPC_ISI_MISS) return PPC_TRAP_ISI;
        if (cause == 0x08000000) return PPC_TRAP_ISI_PROTECT;
        if (cause == 0x10000000) return PPC_TRAP_ISI_NOEXEC;
        return PPC_TRAP_UNKNOWN;
    }
    u32 cause = f->dsisr & ~PPC_DSISR_STORE;
    if (cause == PPC_DSISR_PROTECT) return PPC_TRAP_DSI_PROTECT;
    /* Atomic operation on I/W memory, or EAR-disabled external access. */
    if (cause == 0x04000000 || cause == 0x00100000)
        return PPC_TRAP_DSI_IO;
    if (cause == PPC_DSISR_MISS && !mapped) return PPC_TRAP_DSI_MISS;
    return PPC_TRAP_UNKNOWN;
}
void ppc_trap_dispatch(struct ppc_frame *f)
{
    u32 reason = PPC_TRAP_UNKNOWN;
    u32 msr = ppc_trap_msr();
    int translated = (msr & (PPC_MSR_IR | PPC_MSR_DR | PPC_MSR_EE)) ==
                     (PPC_MSR_IR | PPC_MSR_DR);
    if (!f || !translated) goto fatal;
    if (f->vector == 0x200) {
        /* NetBSD's onfault takes any cause. Here only the bus answers of an empty
         * slot do: TEA, or the bridge's MCP. Parity (7450 includes L1) stops.
         * MPC7450UM table 4-9: SRR0 is a best effort, so accept up to resume. */
        const u32 bus = 0x000c0000u, causes = 0x601f0000u;
        u32 s = f->srr1;
        if (!probe.active || !probe.pci || !(s & PPC_MSR_RI) ||
            !(s & bus) || (s & causes & ~bus) ||
            f->srr0 < probe.pc || f->srr0 >= probe.resume)
            goto fatal;
        probe.active = 0;
        f->srr0 = probe.resume;
        f->srr1 = s & ~causes;
        ++pci_machine_checks;
        return;
    }
    /* Assembly has already tried the HPT spill. Only the supervisor probe
     * may consume its registered continuation before ordinary dispatch. */
    int storage_fault = f->vector == PPC_VECTOR_DSI || f->vector == PPC_VECTOR_ISI;
    if (!(f->srr1 & PPC_MSR_PR) && storage_fault) {
        reason = fault_reason(f);
        if (probe.active && f->srr0 == probe.pc &&
            probe_address_matches(f) &&
            (probe.data ? (reason == PPC_TRAP_DSI_MISS ||
                           reason == PPC_TRAP_DSI_PROTECT ||
                           reason == PPC_TRAP_DSI_IO) : reason == probe.reason)) {
            probe.active = 0;
            f->srr0 = probe.resume;
            return;
        }
    }
    if (f->vector == 0x500 || f->vector == PPC_VECTOR_DEC) {
        /* Extra defensive clearing on entry, beyond the BSD idle examples. */
        f->srr1 &= ~PPC_MSR_POW;
        void (*handler)(struct ppc_frame *) =
            f->vector == 0x500 ? external_handler : dec_handler;
        if (handler) {
            ++kctx_irq_depth;
            handler(f);
            --kctx_irq_depth;
            return;
        }
        reason = PPC_TRAP_UNREGISTERED;
    } else if (f->srr1 & PPC_MSR_PR) {
        if (f->vector == 0xc00) {
            struct arch_syscall call = { f };
            ppc_enable();
            exec_syscall_dispatch(&call);
            (void)ppc_irq_save();
            return;
        }
        if (f->vector == 0x800) {
            reason = PPC_TRAP_FP_UNAVAILABLE;
            if (fatal_ready && ppc_root_current())
                ppc_trap_fatal_sink(f, reason);
        }
        /* Same as the x86 exception stubs (EXC_ENTER): a user trap is an
         * exception context, so the common kill path defers teardown to the
         * setjmp landing, which restores the depth and enables interrupts. */
        ppc_user_fault_kill();
        reason = f->vector == 0x800 ? PPC_TRAP_FP_UNAVAILABLE :
                 PPC_TRAP_USER | PPC_TRAP_UNSUPPORTED;
    } else if (f->vector == 0x700) {
        /* PEM table 6-16: preserve the program exception cause. */
        u32 cause = f->srr1 & 0x001e0000;
        reason = PPC_TRAP_UNKNOWN | PPC_TRAP_UNSUPPORTED;
        if (cause == 0x00100000) reason = PPC_TRAP_PROGRAM_FP | PPC_TRAP_UNSUPPORTED;
        if (cause == 0x00080000) reason = PPC_TRAP_PROGRAM_ILLEGAL | PPC_TRAP_UNSUPPORTED;
        if (cause == 0x00040000) reason = PPC_TRAP_PROGRAM_PRIVILEGED | PPC_TRAP_UNSUPPORTED;
        if (cause == 0x00020000) reason = PPC_TRAP_PROGRAM_TRAP | PPC_TRAP_UNSUPPORTED;
    } else if (f->vector == 0x800) {
        reason = PPC_TRAP_FP_UNAVAILABLE;
    } else if (f->vector == 0x600) {
        reason = PPC_TRAP_ALIGNMENT;
    } else if (f->vector == 0xc00) {
        reason = PPC_TRAP_SC | PPC_TRAP_UNSUPPORTED;
    }
    if (!(f->srr1 & PPC_MSR_PR) && !kctx_irq_depth && resident_fault &&
        (storage_fault || f->vector == 0x600 || f->vector == 0x700))
        resident_fault(f);
fatal:
    probe.active = 0;
    if (f && translated && fatal_ready && ppc_root_current())
        ppc_trap_fatal_sink(f, reason);
    ppc_trap_stop();
}
