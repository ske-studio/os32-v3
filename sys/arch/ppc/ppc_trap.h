/* Kernel-only trap boundary. Call registration with EE=0 on the boot CPU. */
#ifndef OS32_PPC_TRAP_H
#define OS32_PPC_TRAP_H
#include <stdbool.h>
#include "ppc_frame.h"
#include "ppc_pd.h"
enum ppc_trap_reason {
    PPC_TRAP_UNKNOWN = 1, PPC_TRAP_DSI_MISS, PPC_TRAP_DSI_PROTECT,
    PPC_TRAP_DSI_IO, PPC_TRAP_ISI, PPC_TRAP_PROGRAM,
    PPC_TRAP_ALIGNMENT, PPC_TRAP_SC, PPC_TRAP_UNREGISTERED,
    PPC_TRAP_USER,
    PPC_TRAP_ISI_PROTECT, PPC_TRAP_ISI_NOEXEC,
    PPC_TRAP_PROGRAM_FP, PPC_TRAP_PROGRAM_ILLEGAL,
    PPC_TRAP_PROGRAM_PRIVILEGED, PPC_TRAP_PROGRAM_TRAP,
    PPC_TRAP_FP_UNAVAILABLE,
    PPC_TRAP_UNSUPPORTED = 0x100
};
void ppc_user_fault_kill(const struct ppc_frame *f);
void ppc_trap_set_resident_fault(void (*handler)(struct ppc_frame *, u32));
static inline u32 ppc_fault_address(const struct ppc_frame *f)
{
    return f->vector == 0x300 ? f->dar : f->vector == 0x400 ? f->srr0 : 0;
}
void ppc_trap_set_handler(u32 vector, void (*handler)(struct ppc_frame *));
#define PM_DEC_HZ 1000u   /* Physical DEC rate (1ms). */
/* Boot CPU, EE=0. Success arms DEC before the caller may enable EE.
 * tick_hz must be PM_DEC_HZ (1ms DEC); tick_clock_step makes 10ms ticks.
 * Failure leaves existing clock untouched. */
int ppc_dec_start(u32 tb_hz, u32 tick_hz);
/* Boot CPU only, with EE clear at enable and read. */
struct ppc_dec_sample {
    unsigned long long tb_before, tb_after;
    u32 raw_lo, raw_hi;
};
void ppc_dec_sample_enable(bool enable);
int ppc_dec_sample_read(struct ppc_dec_sample *out);
void ppc_decrementer_interrupt(struct ppc_frame *frame);
/* Foreground only; returns with EE enabled. Never call from trap/IRQ. */
void arch_cpu_idle(void);
void arch_cpu_halt(void);
void arch_cpu_stop(void) __attribute__((noreturn));
/* Reader must access software PD/PT physical words via mapped RAM, DR=1.
 * NULL disables walking. Context and table mappings must outlive dispatch. */
void ppc_trap_set_reader(ppc_pd_read_fn reader, void *context);
/* Enable only after root and the sink's I/G MMIO alias are ready. */
void ppc_trap_set_fatal_ready(int ready);

/* Returns 0 if occupied, unaligned, or not a supported negative probe kind. */
int ppc_trap_onfault(u32 pc, u32 va, u32 reason, u32 resume);
/* Diagnostic DSI recovery; returns 0 when occupied or unaligned. */
int ppc_trap_onfault_data(u32 pc, u32 va, u32 resume);
int ppc_trap_onfault_transfer(u32 pc, u32 first, u32 last, u32 width,
                              int store, u32 resume);
int ppc_trap_onfault_pci_read(u32 pc, u32 va, u32 width, u32 resume);
u32 ppc_pci_machine_checks(void);
void ppc_trap_onfault_clear(void);
#endif
