#include "sys/platform/pc98/clock_source.c"
#include "sys.h"

unsigned input_test_irq;
static int tsc_ready = 1;
static struct platform_timer_sample pit = {.count = 200};
static const struct pit_setup setup = {
    .clk_hz = 1000000, .reload = 200, .mode = PIT_MODE_TIMER0, .valid = 1
};
const struct pit_setup *pit_get_setup(void) { return &setup; }
void tick_clock_raw(u32 *lo, u32 *hi) { *lo = 2; *hi = 0; }
void platform_timer_sample(struct platform_timer_sample *out) { *out = pit; }
int pc98_tsc_ready(void) { return tsc_ready; }
int pc98_tsc_read_us(u32 *lo, u32 *hi) { *lo = 5000; *hi = 0; return 0; }

int probe(void)
{
    u32 lo = 0, hi = 1;
    clock_config_rc = 0;
    if (sys_time_now(&lo, &hi) || lo != 5000 || hi) return 20;
    tsc_ready = 0;
    pit.p2 = 1;
    lo = hi = 99;
    if (sys_time_now(&lo, &hi) != OS32_ERR_AGAIN || lo != 99 || hi != 99) return 21;
    pit.p2 = 0;
    if (sys_time_now(&lo, &hi) || lo != 5000 || hi) return 22;
    pit.count -= 10;
    if (sys_time_now(&lo, &hi) || lo != 5010 || hi) return 23;
#ifdef WORK_TIME_DIAG
    if (ktime_clamp_count) return 24;
#endif
    return 0;
}
