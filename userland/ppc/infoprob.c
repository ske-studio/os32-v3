#include "os32api.h"

static int report(KernelAPI *api, const char *message, int status)
{
    while (*message)
        api->shell_putchar(*message++, ATTR_WHITE);
    return status;
}

int main(int argc, char **argv, KernelAPI *api)
{
    u32 lo1 = ~0u, hi1 = ~0u, lo2 = ~0u, hi2 = ~0u;

    (void)argc;
    (void)argv;
    if (api->version < KAPI_VERSION)
        return report(api, "INFO version failed\n", 1);
    if (api->sys_time_now(&lo1, &hi1) || api->sys_time_now(&lo2, &hi2))
        return report(api, "INFO clock unavailable\n", 3);
    /* A freshly booted guest has less than 2^32 microseconds of uptime. */
    if (hi1 || hi2 || !lo1 || lo2 == ~0u || lo2 < lo1)
        return report(api, "INFO clock words failed\n", 4);
    return report(api, "INFO OK\n", 0);
}
