#ifndef OS32_POWERMAC_KBOOT_DETACH_H
#define OS32_POWERMAC_KBOOT_DETACH_H
#include "kboot_info.h"
#include "rh_observe.h"
#include "../../arch/ppc/cpu_family.h"

static inline __attribute__((always_inline, noreturn)) void pm_kboot_detach(struct pm_kboot_info *info)
{
#if PM_RH_BAND != 2
    info->of_calls_at_detach = ofw_detach();
#endif
    if (ppc_family_of(ppc_mfpvr()) == PPC_7400_PAIR) ppc_7400_stream_stop();
#if PM_RH_BAND == 2
    pm_rh_of_mark(3);
    info->of_calls_at_detach = ofw_detach();
#endif
    pm_kernel_takeover(info);
}
#endif
