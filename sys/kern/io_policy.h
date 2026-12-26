#ifndef IO_POLICY_H
#define IO_POLICY_H

#include "types.h"

/* IO_TIER §4/§6: permanent service IDs (not registration indexes). */
enum {
    IO_SVC_NE2K_BH = 1,
    IO_SVC_NET_RX = 2,
    IO_SVC_TSC_CALIBRATE = 3,
    IO_SVC_LAN_BULK = 4
};

/* Default and allowed range from the constant table (registration check). */
int io_policy_limits(u32 id, u8 *default_tier, u32 *default_budget_us,
                     u32 *budget_min_us, u32 *budget_max_us);
#endif
