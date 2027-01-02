#include "ppc_trap.h"
#include "ppc_tb.h"
#include "via_window.h"
#include "rh_observe.h"
#include "sys/hal/time/cpu_calibrate.h"
/* Integer CPU0 timebase provider. PEM 2.2.1: coherent upper/lower/upper;
 * MPC7450UM 4.6.9 / PEM 6.4.9: TB/DEC are not the CPU core clock.
 * BSD references: macppc/clock.c (OpenBSD) 119-129,251-261;
 * powerpc/clock.c (NetBSD) 108-116,139-159. DEC programming belongs to F2. */
#include "clock_source.h"
#include "sys/kern/io_clock.h"
#include "sys/kern/irq/tick_budget.h"
#include "platform_timer.h"
#include "kboot_info.h"
#include "os32_kapi_shared.h"

static struct clock_info clock_state;
static u32 bound_hz, us_mul, us_shift;
static unsigned long long origin;
/* IO_TIER_DESIGN §5/P5: published together at boot, before readers run. */
#define PM_IO_CLOCK_SOURCE 1u
static struct {
    u32 mul, shift, source, generation;
} io_clock;
static u32 io_generation;

/* Boot foreground, EE=0, before init; retain no snapshot pointer. */
void pm_clock_bind(const struct pm_kboot_info *info)
{
    clock_state = (struct clock_info){0};
    io_clock = (typeof(io_clock)){0};
    bound_hz = info ? info->tb_hz : 0;
}

void cpu_delay_us(u32 us)
{
    if (us > CPU_DELAY_US_MAX) us = CPU_DELAY_US_MAX;
    u64 start = ppc_read_tb64();
    u64 ticks = ((u64)bound_hz * us + 999999) / 1000000;
    while (ppc_read_tb64() - start < ticks) {}
}

u32 cpu_loops_per_tick(void) { return 0; }

/* Physical DEC Hz; the public tick remains OS32_TICK_HZ. */
int platform_clock_init(u32 tick_hz)
{
    clock_state = (struct clock_info){0};
    io_clock = (typeof(io_clock)){0};
    /* Admission policy, not a core-clock estimate: 1MHz..1GHz covers
     * PowerMac bus-derived TB rates, with >=1 count/us and bounded
     * remainder*1000000 below 10^15. OF CPU timebase-frequency is required. */
    if (bound_hz < 1000000 || bound_hz > 1000000000 || tick_hz != PM_DEC_HZ)
        return OS32_ERR_INVAL;
    origin = ppc_read_tb64();
    clock_state.tick_hz = tick_hz;
    clock_state.counter_hz = bound_hz;
    u32 shift = 41;
    u64 factor;
    while ((factor = (1000000ULL << shift) / bound_hz) > 0xffffffffu) shift--;
    us_mul = (u32)factor;
    us_shift = shift;

    shift = 32;
    unsigned long long mul;
    do {
        mul = ((unsigned long long)bound_hz << shift) / 1000000;
        if (mul < (1ULL << 32)) break;
        shift--;
    } while (1);
    ++io_generation; /* First issue is 1; 2^32 issues are outside the lifecycle. */
    io_clock = (typeof(io_clock)){(u32)mul, shift, PM_IO_CLOCK_SOURCE, io_generation};
    clock_state.ready = 1;
    tick_budget_config();
    pm_io_clock_install(); /* IO_TIER P6 */
    /* Install DEC before EE can deliver a pending firmware exception. */
    if (ppc_dec_start(bound_hz, tick_hz)) return OS32_ERR_INVAL;
    ppc_dec_sample_enable(true);
    pm_via_prepare();
#if PM_RH_BAND == 2
    pm_rh_stage(11);
#endif
    return 0;
}

void platform_clock_info(struct clock_info *out) { *out = clock_state; }

void platform_clock_read(struct platform_clock_value *out)
{
    out->hz = bound_hz;
    out->is_8mhz = 0;
}

int platform_clock_read_us(u32 *lo, u32 *hi)
{
    if (!clock_state.ready) return OS32_ERR_NOSYS;
    unsigned long long delta = ppc_read_tb64() - origin;
    /* 1 MHz..1 GHz: shift 31..41, m < 2^32, (2^32-1)*m + (m-1) < 2^64.
     * floor(delta*m/2^shift) <= delta < 2^64, including shift 31. */
    u64 low = (u64)(u32)delta * us_mul;
    u64 high = (delta >> 32) * us_mul + (low >> 32);
    u64 us = us_shift == 31 ? (high << 1) | ((u32)low >> 31) : high >> (us_shift - 32);
    *lo = (u32)us;
    *hi = (u32)(us >> 32);
    return 0;
}

static int pm_io_clock_read(u32 *count, u32 *source, u32 *generation)
{
    if (!io_clock.source) return OS32_ERR_NOSYS;
    *count = (u32)ppc_read_tb64();
    *source = io_clock.source;
    *generation = io_clock.generation;
    return 0;
}

static int pm_io_clock_us_to_count(u32 us, u32 source, u32 generation, u32 *count)
{
    if (!io_clock.source) return OS32_ERR_NOSYS;
    if (source != io_clock.source || generation != io_clock.generation)
        return OS32_ERR_AGAIN;
    unsigned long long value = ((unsigned long long)us * io_clock.mul) >> io_clock.shift;
    if (value >= (1ULL << 31)) return OS32_ERR_AGAIN;
    *count = (u32)value;
    return 0;
}

const struct io_clock_ops pm_io_clock_ops = {
    .read = pm_io_clock_read,
    .us_to_count = pm_io_clock_us_to_count,
    .read_us = platform_clock_read_us,
};

void pm_io_clock_install(void)
{
    if (io_clock.source) io_clock_set_ops(&pm_io_clock_ops);
}
