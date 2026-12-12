#include "gx_internal.h"

/* F-3b supplies the pixel fallback for an unissued operation. */
int gx_op_fallback(GX *g, const GFX2_Op *op)
{
    (void)g;
    (void)op;
    return OS32_ERR_NOSYS;
}

/* F-3d supplies the pixel fallback for an unissued extension. */
int gx_ext_fallback(GX *g, const GFX2_ExtHeader *cmd)
{
    (void)g;
    (void)cmd;
    return OS32_ERR_NOSYS;
}
