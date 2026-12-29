#ifndef PLATFORM_HWB_H
#define PLATFORM_HWB_H

#include "sys/kern/kdebug/hwb_wire.h"

#include "kdebug_imports.h"

static inline u32 platform_hwb_iotime(struct hw_time_req *t)
{
    (void)t;
    return HW_NOSYS;
}

static inline u32 platform_hwb_abort_take(void)
{
    return exec_hwb_abort_take();
}

static inline u32 platform_hwb_phys_check(u32 addr, u32 width, u32 bytes)
{
    return pm_hwb_phys_check(addr, width, bytes);
}

static inline u32 platform_hwb_phys(struct hw_req *req)
{
    return pm_hwb_phys(req);
}

static inline u32 platform_hwb_block(struct hw_block_req *block)
{
    return pm_hwb_block(block);
}

static inline u32 platform_hwb_io(struct hw_req *req)
{
    (void)req;
    return HW_NOSYS;
}

#endif
