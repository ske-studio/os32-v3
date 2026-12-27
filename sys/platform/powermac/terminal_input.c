#include "lan_boot.h"
static u64 pm_terminal_tb(void)
{
    u32 hi, lo, again;
    do {
        __asm__ volatile("mftbu %0" : "=r"(hi));
        __asm__ volatile("mftb %0" : "=r"(lo));
        __asm__ volatile("mftbu %0" : "=r"(again));
    } while (hi != again);
    return ((u64)hi << 32) | lo;
}

void pm_terminal_poll(void)
{
    pm_lan_poll(pm_terminal_tb());
}
