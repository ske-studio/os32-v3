/* Host counter for the CPU serialization boundary. */
void test_serialize(void);
#define arch_cpu_serialize test_serialize
static inline void arch_dma_flush(const void *p, unsigned n, int to_device) { (void)p; (void)n; (void)to_device; }
