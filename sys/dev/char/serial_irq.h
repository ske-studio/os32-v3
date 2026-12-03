#ifndef SERIAL_IRQ_H
#define SERIAL_IRQ_H

#include "types.h"

/* Drain IRQ4 with IRQs excluded. A nonzero capture result consumes the byte. */
void serial_irq_drain(int (*capture)(u8));

#endif
