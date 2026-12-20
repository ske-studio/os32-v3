#ifndef OS32_OPNA_KERNEL_H
#define OS32_OPNA_KERNEL_H

#include "opna.h"

/* ADPCM-B only. Supply page-aligned zeroed state and separate zeroed RAM.
 * Serialize calls with IRQ rendering. Register numbers include the bank. */
unsigned opna_b_size(void);
void opna_b_init(void *state, unsigned char *ram);
void opna_b_reset(void *state);
void opna_b_write(void *state, unsigned reg, unsigned char value);
unsigned char opna_b_read(void *state, unsigned reg);
unsigned char opna_b_status(void *state, unsigned char timers);
void opna_b_render(void *state, short *lr, unsigned frames);

/* The level is the IRQ line after this operation, including held assertions.
 * Obtaining it together with the result never consumes a second status byte. */
int opna_kernel_init(void *state, unsigned bytes, unsigned char *ram, unsigned ram_bytes,
                     unsigned *level);
unsigned opna_kernel_read(void *state, unsigned reg, unsigned status, unsigned *value,
                          unsigned *level);
unsigned opna_kernel_write(void *state, unsigned reg, unsigned char data, unsigned *level);
unsigned opna_kernel_render(void *state, unsigned char *out, unsigned limit,
                            unsigned *edge, unsigned *level);

#endif
