#include "sys/dev/video/geforce/gf_draw_transfer.h"

bool gf_v2_scale_registered(u32 fmt)
{
    return fmt == GFX2_FMT_RGB565;
}

bool gf_v2_mask_registered(u32 fmt, u32 op, u8 alu)
{
    return (fmt == GFX2_FMT_INDEX8 || fmt == GFX2_FMT_RGB565) &&
        (op == GFX2_OP_FILL || op == GFX2_OP_COPY) && (alu == 3 || alu == 6);
}
