#include "os32_kapi_shared.h"
#include "os32_gfx2_draw.h"

OS32_KAPI_LAYOUT_STAMP();
asm(".globl __os32_shlib_dependency\n.set __os32_shlib_dependency,1");
extern int probe_bind(KernelAPI *, const u32 **);
extern int probe_copy(const u32 *, u32, GXRect, int, int);
extern int probe_fill(const u32 *, GXRect, GXColor);

static int run(KernelAPI *api)
{
    const u32 *table;
    GXRect rect = {-17, 23, 31, 47};
    GXColor color = {1, 0xf1234567u};
    api->serial_putchar('E');
    if (probe_bind(api, &table)) return 1;
    if (probe_copy(table, 59, rect, -67, 73) != -11) return 2;
    if (probe_fill(table, rect, color) != -17) return 3;
    api->serial_putchar('P');
    return 0;
}

__attribute__((section(".text.startup"))) void _start(int, char **, KernelAPI *api)
{
    api->sys_exit(run(api));
}
