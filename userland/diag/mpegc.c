#include "os32api.h"

extern KernelAPI *kapi;

static void print(const char *s)
{
    while (*s) kapi->shell_putchar(*s++, ATTR_WHITE);
}

#include "../system/gfxdiag_mpeg.h"

int main(int argc, char **argv, KernelAPI *kernel)
{
    (void)argc;
    (void)argv;
    (void)kernel;
    return mpegdiag();
}
