#include "os32_kapi_shared.h"
#include "os32_gfx2_draw.h"
OS32_KAPI_LAYOUT_STAMP();
static unsigned remaining = 1;
int probe_init(KernelAPI *api)
{
    if (!api || api->version != KAPI_VERSION || !remaining) return OS32_ERR_VERSION;
    api->serial_putchar('I');
    remaining--;
    return 0;
}
