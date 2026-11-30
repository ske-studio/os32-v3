#include "sys/kern/io_work.c"
#include "ktime.h"
#include "sys.h"

unsigned input_test_irq;
static unsigned reads, calls, compat, fail_read;
static u32 sample;
static int clock_rc;
int platform_clock_read_us(u32 *lo, u32 *hi)
{
    if (!input_test_irq) __builtin_trap();
    *lo = sample;
    *hi = 1;
    return clock_rc;
}
static int raw(u32 *value, u32 *source, u32 *gen)
{
    *value = ++reads * 10;
    *source = *gen = 1;
    return reads == fail_read ? -1 : 0;
}
static int convert_us(u32 us, u32 source, u32 gen, u32 *out)
{
    *out = us;
    return 0;
}
unsigned idle_work_compat_count(void) { return compat; }
void idle_work_compat_run(void) { ++calls; }
static int step(void *arg, struct io_slice *slice)
{
    return ++calls == 1 ? IO_MORE : -7;
}

int probe(void)
{
    u32 lo = 0, hi = 0;
    sample = 100;
    if (sys_time_now(&lo, &hi) || lo != 100 || hi != 1) return 1;
    if (sys_time_now(&lo, &hi) || lo != 100) return 2;
#ifdef WORK_TIME_DIAG
    if (ktime_clamp_count) return 3;
#endif
    sample = 99;
    if (sys_time_now(&lo, &hi) || lo != 100) return 4;
#ifdef WORK_TIME_DIAG
    if (ktime_clamp_count != 1) return 5;
#endif
    sample = 120;
    clock_rc = -7;
    lo = hi = 50;
    if (sys_time_now(&lo, &hi) != -7 || lo != 50 || hi != 50 || input_test_irq) return 6;
    clock_rc = 0;
    if (sys_time_now(&lo, &hi) || lo != 120 || hi != 1) return 7;

    struct io_clock_ops ops = {raw, convert_us, 0};
    struct io_desc desc = {.id = IO_SVC_INPUT_REPEAT, .default_tier = 2,
        .default_budget_us = INPUT_REPEAT_US, .budget_min_us = INPUT_REPEAT_US,
        .budget_max_us = INPUT_REPEAT_US, .max_unit_us = 1, .step = step};
    io_clock_set_ops(&ops);
    if (io_register(&desc) || io_dispatch(500) || reads) return 8;
    compat = 1;
    io_request(desc.id);
    fail_read = 3; /* The compat callback's final read fails after IO_MORE. */
    if (io_dispatch(500) != 2 || calls != 2 || reads != 3 || rounds[0]) return 9;
    if (io_dispatch(500) != 2 || calls != 4 || reads != 6 || rounds[0] != 1) return 10;
#ifdef WORK_TIME_DIAG
    if (stats.callbacks != 4 || stats.reads != 6 || stats.last_error != -7 ||
        stats.clock_failures != 1 || stats.max_count != 20 ||
        io_dispatch_total_count() != 30) return 11;
#endif
    return 0;
}
