#include "r128_send.h"

/* STUB(R8a): 描き先と深度面の配置を決める */
int r128_3d_layout(void *ctx, const struct gfx2_surf *s, struct gfx2_surf_layout *out)
{
    (void)ctx;
    (void)s;
    (void)out;
    return OS32_ERR_NOSYS;
}

/* STUB(R8a): 3D 命令の対応を調べる */
int r128_3d_check(void *ctx, const struct gfx2_ext *x)
{
    (void)ctx;
    (void)x;
    return OS32_ERR_NOSYS;
}

/* STUB(R8a): 3D に切り替えて命令を送る */
int r128_3d_emit(void *ctx, const struct gfx2_ext *x)
{
    (void)ctx;
    (void)x;
    return OS32_ERR_IO;
}
