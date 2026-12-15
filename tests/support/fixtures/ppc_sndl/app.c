#include "sndl.h"
volatile unsigned resume_probe;

int main(int argc, char **argv, KernelAPI *api)
{
    (void)argc;
    (void)argv;
    api->kprintf(7, "probe ready\n");
    while (!resume_probe) {}
#ifndef PLAIN
    if (sndl_init(api)) return 1;
#endif
    api->kprintf(7, "probe done\n");
    return 0;
}
