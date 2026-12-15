#include "av_contract.h"
#include "in2_int.h"

void in2_pad_stop_all(void) {}

extern int res_owner_get(void);

static int foreground(void)
{
    int owner = res_owner_get();
    return owner && owner == av_focus_owner();
}

int in2_pad_state(u32 slot, IN2_PadState *o)
{
    if (slot >= IN2_MAX_PADS || !o) return OS32_ERR_INVAL;
    return OS32_ERR_NOTFOUND;
}

int in2_pad_caps(u32 slot, IN2_PadCaps *o)
{
    if (slot >= IN2_MAX_PADS || !o) return OS32_ERR_INVAL;
    return OS32_ERR_NOTFOUND;
}

int in2_pad_vibrate(u32 slot, const IN2_Vibration *v)
{
    if (slot >= IN2_MAX_PADS || !v) return OS32_ERR_INVAL;
    if (!foreground()) return OS32_ERR_BUSY;
    return OS32_ERR_NOTFOUND;
}
