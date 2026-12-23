#include "gfx_monitor.h"
#include "bootjson.h"
#include "kstring.h"

static struct gfx_monitor_range declared;

void gfx_monitor_configure(const char *h, const char *v, const char *clk)
{
    unsigned h1, h2, v1, v2, mhz, unused;
    declared.pixclk_max_khz = 0;
    if (bootjson_range(MON_HORIZONTAL,h,kstrlen(h),&h1,&h2) &&
        bootjson_range(MON_VERTICAL,v,kstrlen(v),&v1,&v2) &&
        bootjson_range(MON_CLOCK,clk,kstrlen(clk),&unused,&mhz))
        declared = (struct gfx_monitor_range){h1,h2,v1,v2,mhz*1000};
}

const struct gfx_monitor_range *gfx_monitor_declared(void)
{
    return declared.pixclk_max_khz ? &declared : NULL;
}
