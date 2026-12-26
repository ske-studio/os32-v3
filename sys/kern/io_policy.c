/* Fixed service defaults and registration bounds. */
#include "io_policy.h"
#include "os32_kapi_shared.h"

#define POLICY_SERVICES 4
struct policy_rule { u32 id, budget, min, max; u8 tier; };
static const struct policy_rule rules[POLICY_SERVICES] = {
    /* [推] Existing NIC demux 120us (IO_TIER §3); range within §5's 500us. */
    { IO_SVC_NE2K_BH, 120, 1, 500, 2 },
    /* [推] RX shares that 120us ceiling (§3); min/max within the FG1 round. */
    { IO_SVC_NET_RX, 120, 1, 500, 2 },
    /* [推] Finite calibration (§3): 120us start, 1..500us within §5's round. */
    { IO_SVC_TSC_CALIBRATE, 120, 1, 500, 3 },
    /* LAN_BULK_DESIGN §4: 440us / 4 units (units owned by LAN's slice).
     * [推] 1..500us range bounded by IO_TIER §5; not a unit-time guarantee. */
    { IO_SVC_LAN_BULK, 440, 1, 500, 2 }
};

static int index_of(u32 id)
{
    for (int i = 0; i < POLICY_SERVICES; ++i)
        if (rules[i].id == id) return i;
    return -1;
}

int io_policy_limits(u32 id, u8 *default_tier, u32 *default_budget_us,
                     u32 *budget_min_us, u32 *budget_max_us)
{
    int i = index_of(id);
    if (i < 0) return OS32_ERR_NOTFOUND;
    if (default_tier) *default_tier = rules[i].tier;
    if (default_budget_us) *default_budget_us = rules[i].budget;
    if (budget_min_us) *budget_min_us = rules[i].min;
    if (budget_max_us) *budget_max_us = rules[i].max;
    return 0;
}
