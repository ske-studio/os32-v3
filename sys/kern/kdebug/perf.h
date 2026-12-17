#ifndef KDEBUG_PERF_H
#define KDEBUG_PERF_H
#include "perf_contract.h"
#include "os32_kapi_shared.h"

static inline i32 perf_read(void *buf, u32 size)
{
    struct perf_view *v = buf;
    if (!v || size != sizeof(*v) || !v->out) return OS32_ERR_INVAL;
    *v->out = v->info;
    return 0;
}
#endif
