#ifndef IO_H
#define IO_H
unsigned int inp(unsigned int port);
void outp(unsigned int port, unsigned int value);
#ifdef FM_PROBE_MODEL
extern unsigned fm_if;
static inline unsigned irq_save(void) { unsigned old = fm_if; fm_if = 0; return old; }
static inline void irq_restore(unsigned flags) { fm_if = flags; }
#else
static inline unsigned int irq_save(void) { return 0; }
static inline void irq_restore(unsigned int flags) { (void)flags; }
#endif
static inline void io_wait(void) {}
static inline void io_wait_n(unsigned int n) { (void)n; }
void _stop(void);
#endif
