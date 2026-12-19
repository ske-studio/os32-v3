#ifndef OS32_KDEBUG_MEASURE_H
#define OS32_KDEBUG_MEASURE_H

#ifdef LANBENCH_MEASURE
#include "types.h"
enum bulk_field { BP_ELAPSED, BP_FRAMES, BP_DISPATCH, BP_HANDOFF, BP_NIC_COPY,
    BP_LINK_COPY, BP_SAVE_COPY, BP_RX_IRQ, BP_TX_IRQ, BP_NO_YIELD,
    BP_IDLE, BP_IRQ, BP_FG, BP_FIELDS };
unsigned long long bulk_stamp(void);
void bulk_end(enum bulk_field field, unsigned long long start);
void bulk_irq(int enter);
void bulk_count(enum bulk_field field);
void bulk_yield(void);
int bulk_call(u32 op, void *buf, u32 size);
#define BULK_OBSERVE(...) __VA_ARGS__
#else
#define BULK_OBSERVE(...)
#endif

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
