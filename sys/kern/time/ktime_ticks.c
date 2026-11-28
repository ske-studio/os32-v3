#include "ktime_contract.h"
#include "kernel_tick.h"

u32 ktime_ticks(void)
{
    return tick_count;
}
