#define main guest_main
#include "userland/diag/lanbench.c"
#undef main

static uint64_t clock_us = UINT32_MAX - 100;
static int clock_read(u32 *lo, u32 *hi)
{
    clock_us += 100;
    *lo = clock_us;
    *hi = clock_us >> 32;
    return 0;
}

int main(void)
{
    KernelAPI api = {.sys_time_now=clock_read};
    bench_api = &api;
    struct sample s = {0};
    if (now(&s) != UINT32_MAX || now(&s) != (uint64_t)UINT32_MAX + 100) return 1;
    if (crc32_core_final(crc32_core_update(initial_crc(), "123456789", 9)) != 0xcbf43926)
        return 2;
    if (transfer_result(3, 4, 1) != LB_READ || transfer_result(3, 4, 0) != LB_WRITE ||
        transfer_result(-1, 1, 1) != LB_READ || transfer_result(4, 4, 0) != LB_OK)
        return 3;
    return micro(1);
}
