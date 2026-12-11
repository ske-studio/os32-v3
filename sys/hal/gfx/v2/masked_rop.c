#include "gfx2_sw.h"

int gfx2_run_masked(const struct gfx2_exec *ex, struct gfx2_rect *touched)
{
    if (ex->op->op == GFX2_OP_LINE) return gfx2_sw_line_masked(ex, touched, ex->planemask);
    return gfx2_sw_rop_rows(ex, touched, true);
}
