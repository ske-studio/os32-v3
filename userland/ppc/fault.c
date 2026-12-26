#include "os32api.h"

int main(int argc, char **argv, KernelAPI *api)
{
    (void)argv;
    if (argc > 1) return api->exec_run("p3-kfault");
    *(volatile unsigned int *)(void *)main = 0;
    return 0;
}
