#ifndef PLATFORM_IO_H
#define PLATFORM_IO_H

/* Only the media selector may use ports in the linked FDC code. */
unsigned int fdc_probe_in(unsigned int port);
void fdc_probe_out(unsigned int port, unsigned int value);

static inline unsigned int inp(unsigned int port) { return fdc_probe_in(port); }
static inline void outp(unsigned int port, unsigned int value) { fdc_probe_out(port, value); }
static inline void io_wait(void) { __builtin_trap(); }

#endif
