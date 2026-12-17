#include "os32api.h"

extern KernelAPI *kapi;

static void print(const char *s)
{
    while (*s) kapi->shell_putchar(*s++, ATTR_WHITE);
}

#include "../system/gfxdiag_mpeg.h"

int main(int argc, char **argv, KernelAPI *kernel)
{
    int seconds = diag_option(kernel, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    return mpegdiag(seconds);
}
