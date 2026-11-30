extern int has_tsc;
static inline int arch_cpu_has_tsc(void) { return has_tsc; }
static inline void arch_cpu_serialize(void) {}
