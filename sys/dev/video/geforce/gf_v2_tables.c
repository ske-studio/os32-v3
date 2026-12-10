/* No hardware pixel classes have been qualified yet. */
#include "gf_draw_transfer.h"

bool gf_v2_scale_registered(u32 fmt)
{
    (void)fmt;
    return false;
}

bool gf_v2_mask_registered(u32 fmt, u32 op, u8 alu)
{
    (void)fmt;
    (void)op;
    (void)alu;
    return false;
}
