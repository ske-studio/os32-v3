#ifndef KDEBUG_HWB_WIRE_H
#define KDEBUG_HWB_WIRE_H
#include "hwb_contract.h"
#ifdef __KERNEL_BUILD__
/* Private dbg_call entry: validate size/version before access. Return 0 on
 * accepted request, OS32_ERR_INVAL on bad wire, OS32_ERR_NOSYS if unavailable.
 * No request output may be used on a nonzero call return. */
i32 hwb_access(void *buf, u32 size);
#endif
#endif
