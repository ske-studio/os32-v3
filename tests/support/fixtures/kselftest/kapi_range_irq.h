#ifndef __ASSEMBLER__
#define ARCH_IO_H
#include "../input_policy/arch_io.h"
static inline void _enable(void) { input_test_irq = 0; }
static inline int _irq_enabled(void) { return !input_test_irq; }
static inline void _halt(void) { __builtin_trap(); }
static inline void _stop(void) { __builtin_trap(); }
#endif
