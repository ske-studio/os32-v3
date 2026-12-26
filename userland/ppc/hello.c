#include "os32api.h"

int main(int argc, char **argv, KernelAPI *api)
{
    const char *name = argv[0];
    const char *p;
    const char *end;

    for (p = name; *p; ++p)
        if (*p == '/')
            name = p + 1;
    for (end = name; *end && *end != '.'; ++end) {}
    for (p = name; p < end; ++p)
        api->shell_putchar(*p, ATTR_WHITE);
    if (argc > 1) {
        api->shell_putchar(' ', ATTR_WHITE);
        for (p = argv[1]; *p; ++p)
            api->shell_putchar(*p, ATTR_WHITE);
    }
    api->shell_putchar('\n', ATTR_WHITE);
    return 7;
}
