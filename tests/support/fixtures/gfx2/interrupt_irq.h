/* Model the foreground IRQ state for the interrupt/display regression. */
#include "io.h"
static inline int _irq_enabled(void) { return !input_test_irq; }
