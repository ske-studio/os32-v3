#include "r128_send.h"

/* STUB(R8b): 描画条件を調べる */
int r128_3d_draw_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st, const GFX2_3dDraw *draw)
{
    (void)x;
    (void)st;
    (void)draw;
    return OS32_ERR_NOSYS;
}

/* STUB(R8b): 描画命令を送る */
int r128_3d_draw(const struct gfx2_ext *x, const struct gfx2_3d_state *st, const GFX2_3dDraw *draw)
{
    (void)x;
    (void)st;
    (void)draw;
    return OS32_ERR_IO;
}
