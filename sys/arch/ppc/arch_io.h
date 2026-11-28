#ifndef OS32_PPC_ARCH_IO_H
#define OS32_PPC_ARCH_IO_H
#include "ppc_frame.h"
unsigned int ppc_load8(unsigned int va);
void ppc_store8(unsigned int va, unsigned int value);
void ppc_sync(void);
u32 ppc_read_tb(void);
void ppc_enable(void);
u32 ppc_irq_save(void);
void ppc_irq_restore(u32 saved_msr);
int ppc_irq_enabled(void);
static inline void _enable(void) { ppc_enable(); }
static inline void _disable(void) { ppc_disable(); }
static inline unsigned int irq_save(void) { return ppc_irq_save(); }
static inline void irq_restore(unsigned int flags) { ppc_irq_restore(flags); }
static inline int _irq_enabled(void) { return ppc_irq_enabled(); }
static inline void _lidt(void *p) { ppc_vector_install(p); }
/* Foreground only; returns with EE enabled. Never call from trap/IRQ. */
void arch_cpu_idle(void);
void arch_cpu_halt(void);
void arch_cpu_stop(void) __attribute__((noreturn));
static inline void _idle(void) { arch_cpu_idle(); }
static inline void _halt(void) { arch_cpu_halt(); }
static inline void _stop(void) { arch_cpu_stop(); }
#endif
