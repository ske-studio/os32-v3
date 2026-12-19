#include "rx_work.h"
#include "nic.h"

u32 net_rx_clock_failures;
void rx_work_begin(struct rx_work_budget *b, u32 units)
{
    b->strict = 0;
    b->used = 0;
    b->max_units = ~0u;
    b->slice = 0;
    if (io_slice_begin(&b->local, NET_RX_WORK_LIMIT_US, units) < 0)
        net_rx_clock_failures++;
    else b->slice = &b->local;
}

void rx_work_from_slice(struct rx_work_budget *b, struct io_slice *slice)
{
    b->strict = 0;
    b->used = 0;
    b->max_units = ~0u;
    b->slice = slice;
}

void rx_work_from_slice_capped(struct rx_work_budget *b, struct io_slice *slice)
{
    rx_work_from_slice(b, slice);
    b->max_units = NET_RX_SCAN_MAX;
}

void rx_work_from_shared(struct rx_work_budget *b, struct io_slice *slice)
{
    rx_work_from_slice(b, slice);
    b->strict = 1;
    b->max_units = 1;
}

int rx_work_take(struct rx_work_budget *b)
{
    if (b->used >= b->max_units) return 0;
    if (!b->slice) return 0;
    /* Legacy budgets allow the first unit: the window may already have elapsed before
     * the first take, and PPC GEM has no tick rescue, so 0 would stall RX. */
    if (!io_slice_take(b->slice) && (b->strict || b->used)) return 0;
    b->used++;
    return 1;
}
