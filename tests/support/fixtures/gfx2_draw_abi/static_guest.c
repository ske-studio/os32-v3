#include "os32_kapi_shared.h"

OS32_KAPI_LAYOUT_STAMP();
extern int probe(void);

__attribute__((section(".text.startup"))) void _start(int, char **, KernelAPI *api)
{
    int rc = probe();
    if (!rc) {
        api->serial_putchar('S');
        api->serial_putchar('\n');
    }
    api->sys_exit(rc);
}
