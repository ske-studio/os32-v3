#ifndef OS32_OPNA_KERNEL_H
#define OS32_OPNA_KERNEL_H

#include "opna.h"

/* The level is the IRQ line after this operation, including held assertions.
 * Obtaining it together with the result never consumes a second status byte. */
int opna_kernel_init(void *state, unsigned bytes, unsigned char *ram, unsigned ram_bytes,
                     unsigned *level);
unsigned opna_kernel_read(void *state, unsigned reg, unsigned status, unsigned *value,
                          unsigned *level);
unsigned opna_kernel_write(void *state, unsigned reg, unsigned char data, unsigned *level);
unsigned opna_kernel_render(void *state, unsigned char *out, unsigned limit, unsigned stride,
                            unsigned phase, unsigned *edge, unsigned *level);

#endif
