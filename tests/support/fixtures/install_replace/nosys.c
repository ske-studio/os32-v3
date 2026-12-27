#include "os32_kapi_shared.h"

int wrap_ide_flush(int drv);
static int allowed, flushes;
int exec_disk_write_allowed(void) { return allowed; }
int platform_ide_flush(int drv)
{
    flushes++;
    return drv == 1 ? OS32_ERR_IO : 0;
}
int main(void)
{
    if (wrap_ide_flush(0) != -1 || flushes) return 2;
    allowed = 1;
    if (wrap_ide_flush(0) || wrap_ide_flush(1) != OS32_ERR_IO || flushes != 2) return 2;
    return 0;
}
