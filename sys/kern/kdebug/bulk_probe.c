#include "kdebug_measure.h"
#include "clock_source.h"
#include "io.h"
#include "kstring.h"
#include "os32_kapi_shared.h"

#ifdef TICK_PROBE
#include "lan_contract.h"
static u32 initial_rx_irq, initial_tx_irq;
#endif

typedef unsigned long long ticks;
static struct {
    ticks value[BP_FIELDS], start, last_yield, irq_start;
    /* Saved active-clock stamps for the interrupted IRQ priorities. */
    ticks suspended[32], excluded;
    unsigned depth, hz;
    int running, frozen;
} probe;

STATIC_ASSERT(sizeof(probe.value) == 104, lanbench_read_size);

/* Each context advances only while it owns the CPU. */
static ticks stamp(void)
{
    ticks now = platform_bench_ticks();
    return now - probe.excluded;
}

ticks bulk_stamp(void)
{
    unsigned flags = irq_save();
    ticks t = probe.running ? stamp() : 0;
    irq_restore(flags);
    return t;
}

void bulk_end(enum bulk_field field, ticks start)
{
    unsigned flags = irq_save();
    if (probe.running) probe.value[field] += stamp() - start;
    irq_restore(flags);
}

void bulk_count(enum bulk_field field)
{
    unsigned flags = irq_save();
    if (probe.running) probe.value[field]++;
    irq_restore(flags);
}

void bulk_irq(int enter)
{
    if (!probe.running) return;
    ticks now = platform_bench_ticks();
    if (enter) {
        /* CTRL+STOP longjmps out of an IRQ without its leave; drop the run
         * instead of indexing past suspended[]. */
        if (probe.depth == sizeof(probe.suspended) / sizeof(probe.suspended[0])) {
            probe.running = 0;
            return;
        }
        if (!probe.depth) probe.irq_start = now;
        probe.suspended[probe.depth++] = now - probe.excluded;
        probe.excluded = 0;
    } else {
        probe.excluded = now - probe.suspended[--probe.depth];
        if (!probe.depth) probe.value[BP_IRQ] += now - probe.irq_start;
    }
}

static void yield_at(ticks t)
{
    ticks elapsed = t - probe.last_yield;
    if (elapsed > probe.value[BP_NO_YIELD]) probe.value[BP_NO_YIELD] = elapsed;
    probe.last_yield = t;
}

void bulk_yield(void)
{
    unsigned flags = irq_save();
    if (probe.running) yield_at(stamp());
    irq_restore(flags);
}

static ticks microseconds(ticks t)
{
    return t / probe.hz * 1000000 + t % probe.hz * 1000000 / probe.hz;
}

int bulk_call(u32 op, void *buf, u32 size)
{
    unsigned flags = irq_save();
    int rc = OS32_ERR_INVAL;
    if (op == LANBENCH_START && ((!buf && !size) || (buf && size == sizeof(u32)))) {
        probe = (typeof(probe)){0};
        probe.hz = platform_bench_hz();
        rc = OS32_ERR_NOSYS;
        if (probe.hz) {
#ifdef TICK_PROBE
            initial_rx_irq = e82557_stat(E82557_BENCH_RX_IRQ);
            initial_tx_irq = e82557_stat(E82557_BENCH_TX_IRQ);
#endif
            probe.last_yield = probe.start = platform_bench_ticks();
            probe.running = 1;
            if (buf) kmemcpy(buf, &probe.hz, sizeof(u32));
            rc = 0;
        }
    } else if (op == LANBENCH_STOP && !buf && !size && probe.running) {
        ticks end = platform_bench_ticks();
        yield_at(end - probe.value[BP_IRQ]);
#ifdef TICK_PROBE
        probe.value[BP_RX_IRQ] += (u32)(e82557_stat(E82557_BENCH_RX_IRQ) - initial_rx_irq);
        probe.value[BP_TX_IRQ] += (u32)(e82557_stat(E82557_BENCH_TX_IRQ) - initial_tx_irq);
#endif
        probe.running = 0;
        irq_restore(flags);
        probe.value[BP_ELAPSED] = microseconds(end - probe.start);
        probe.value[BP_IDLE] = microseconds(probe.value[BP_IDLE]);
        probe.value[BP_IRQ] = microseconds(probe.value[BP_IRQ]);
        probe.value[BP_FG] = probe.value[BP_ELAPSED] - probe.value[BP_IDLE] - probe.value[BP_IRQ];
        probe.value[BP_NO_YIELD] = microseconds(probe.value[BP_NO_YIELD]);
        probe.frozen = 1;
        return 0;
    } else if (op == LANBENCH_READ && buf && size == sizeof(probe.value) && probe.frozen) {
        kmemcpy(buf, probe.value, size);
        rc = 1;
    }
    irq_restore(flags);
    return rc;
}
