/* 期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19 */
#include "sys/net/link.h"
#include "sys/net/nic.h"
#include "sys/kern/io_work.h"

#define CHECK_TYPE(fn, type) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)), type), #fn)

CHECK_TYPE(progress_fg, int (*)(struct io_slice *));
CHECK_TYPE(link_dispatch_fg, int (*)(u32));
