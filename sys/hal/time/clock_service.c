/* Calendar conversion and RTC I/O stay in the provider. */
#include "clock_service.h"

static void clock_empty_date(ClockDate *date)
{
    *date = (ClockDate){0};
}
static void clock_empty_write(const ClockDate *date)
{
    (void)date;
}
static const ClockOps clock_empty = {
    .read_date = clock_empty_date, .write_date = clock_empty_write,
};
static const ClockOps *clock_provider = &clock_empty;

void clock_register(const ClockOps *ops) { clock_provider = ops; }
void clock_read_date(ClockDate *date) { clock_provider->read_date(date); }
void clock_write_date(const ClockDate *date) { clock_provider->write_date(date); }
int clock_cpu_measured(void)
{
    return clock_provider->cpu_measured && clock_provider->cpu_measured();
}
