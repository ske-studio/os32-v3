#include "gf_draw_transfer.h"

bool gf_v2_scale_registered(u32 fmt)
{
    (void)fmt;
    return false;
}

bool gf_v2_mask_registered(u32 fmt, u32 op, u8 alu)
{
    /* Only entries whose masked ROP keeps D when P=0 (low nibble 0xa). */
    return fmt >= GFX2_FMT_RGB565 && fmt <= GFX2_FMT_XRGB8888 &&
        (op == GFX2_OP_FILL || op == GFX2_OP_COPY) &&
        (alu == 1 || alu == 3 || (alu >= 4 && alu <= 7));
}
