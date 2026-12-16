#include "os32api.h"

extern int main(int argc, char **argv, KernelAPI *api);

void sndl_raise_fault(void)
{
    *(volatile unsigned int *)(void *)main = 0;
}
