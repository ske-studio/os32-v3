#ifndef OS32_KDEBUG_MEASURE_H
#define OS32_KDEBUG_MEASURE_H

#ifdef KDEBUG_MEASURE
#include "kdebug_resident_contract.h"

static inline int kdebug_measure_running(void)
{
    return kdebug.state == KDEBUG_RUNNING;
}
#define KDEBUG_ACCOUNT(...) __VA_ARGS__
#else
#define KDEBUG_ACCOUNT(...) ((void)0)
#endif

#endif
