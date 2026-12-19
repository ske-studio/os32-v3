/* 期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19 */
#include "sys/net/link.h"
#include "sys/kern/io_work.h"

#define CHECK_TYPE(fn, type) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)), type), #fn)

CHECK_TYPE(link_dispatch_fg, int (*)(struct io_slice *));
CHECK_TYPE(link_last_fg_jiffy, u32 (*)(void));
CHECK_TYPE(link_irq_rescue_due, int (*)(u32));
CHECK_TYPE(link_tick, void (*)(void));
CHECK_TYPE(link_irq_rescue_tick, void (*)(void));
