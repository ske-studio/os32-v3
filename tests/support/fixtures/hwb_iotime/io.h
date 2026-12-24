unsigned inp(unsigned port);
void outp(unsigned port, unsigned value);
unsigned irq_save(void);
void irq_restore(unsigned flags);
static inline unsigned inpw(unsigned p) { return 0; }
static inline void outpw(unsigned p, unsigned v) {}
