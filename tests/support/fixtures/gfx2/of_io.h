/* Host model for the PowerMac provider's VGA byte accesses. */
struct of_io_log {
    unsigned mode, loads, read_va, stores;
    struct { unsigned va, value; } writes[8192];
};
extern struct of_io_log of_io;

static inline unsigned ppc_load8(unsigned va)
{
    of_io.loads++;
    of_io.read_va = va;
    return of_io.mode;
}

static inline void ppc_store8(unsigned va, unsigned value)
{
    unsigned i = of_io.stores++;
    if (i < sizeof(of_io.writes) / sizeof(of_io.writes[0])) {
        of_io.writes[i].va = va;
        of_io.writes[i].value = value;
    }
}
