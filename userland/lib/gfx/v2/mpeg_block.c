#include "mpeg_int.h"

int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd)
{
    struct mpeg_shape sh;
    int rc = gx_live(g);
    if (rc) return rc;
    if (!cmd) return OS32_ERR_INVAL;
    rc = mpeg_shape(cmd, &sh);
    if (rc) return rc;
    return cmd->check ? GFX2_HOW_NOSUPPORT : OS32_ERR_NOSYS;
}
