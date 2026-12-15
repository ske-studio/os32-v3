/* CPL=3 cost of one side-effect-free KAPI call, measured in batches. */
#include "os32api.h"
#include <stdint.h>
#include <stdio.h>

#define KAPI_COST_CALLS 1000

int main(int argc, char **argv, KernelAPI *api)
{
    GFX2_SessionInfo si;
    u32 lo0, hi0, lo1, hi1;
    uint64_t start, end;
    int i;

    (void)argc;
    (void)argv;
    GFX2_AdapterInfo info;
    int a, count = api->gfx2_adapter_count();
    for (a = 0; a < count; ++a)
        if (!api->gfx2_adapter_info(a, &info) && (info.flags & GFX2_AF_ACTIVE)) break;
    if (a >= count || api->gfx2_session_info(a, &si)) return 1;
    if (api->sys_time_now(&lo0, &hi0) != 0) {
        printf("kapi_cost: clock unavailable\n");
        return 1;
    }
    for (i = 0; i < KAPI_COST_CALLS; ++i)
        api->gfx2_session_info(a, &si);
    if (api->sys_time_now(&lo1, &hi1) != 0) {
        printf("kapi_cost: clock unavailable\n");
        return 1;
    }
    start = ((uint64_t)hi0 << 32) | lo0;
    end = ((uint64_t)hi1 << 32) | lo1;
    if (end < start) {
        printf("kapi_cost: clock went backwards\n");
        return 1;
    }
    /* 1000 calls and 1000 ns/us cancel exactly. */
    printf("gfx2_session_info: %llu ns/call\n", (unsigned long long)(end - start));
    return 0;
}
