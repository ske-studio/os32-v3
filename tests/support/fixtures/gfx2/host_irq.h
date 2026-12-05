#ifndef GFX2_HOST_IRQ_H
#define GFX2_HOST_IRQ_H

/* qemu-user cannot execute CLI. These fixtures run on one foreground path. */
#define ARCH_IO_H
static inline unsigned int irq_save(void) { return 0; }
static inline void irq_restore(unsigned int flags) { (void)flags; }

#endif
