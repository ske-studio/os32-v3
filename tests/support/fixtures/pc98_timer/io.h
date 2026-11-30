#ifndef IO_H
#define IO_H
extern unsigned enabled;
unsigned int inp(unsigned int port);
void outp(unsigned int port, unsigned int value);
static inline unsigned irq_save(void)
{
    unsigned old = enabled;
    enabled = 0;
    return old;
}
static inline void irq_restore(unsigned old) { enabled = old; }
static inline int _irq_enabled(void) { return enabled; }
#endif
