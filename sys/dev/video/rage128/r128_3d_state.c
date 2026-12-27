#include "r128_send.h"

/* STUB(R8d): 3D 状態を検査する */
int r128_3d_state_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st)
{
    (void)x;
    (void)st;
    return OS32_ERR_NOSYS;
}

/* STUB(R8d): 3D 状態を書き込む */
int r128_3d_state(const struct gfx2_ext *x, const struct gfx2_3d_state *st)
{
    (void)x;
    (void)st;
    return OS32_ERR_IO;
}
