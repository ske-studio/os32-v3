#include "r128_send.h"

/* STUB(R8c): テクスチャの配置を決める */
int r128_3d_tex_layout(const struct gfx2_surf *s, struct gfx2_surf_layout *out)
{
    (void)s;
    (void)out;
    return OS32_ERR_NOSYS;
}

/* STUB(R8c): 指定ユニットのテクスチャを調べる */
int r128_3d_tex_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st, u32 unit)
{
    (void)x;
    (void)st;
    (void)unit;
    return OS32_ERR_NOSYS;
}

/* STUB(R8c): テクスチャを設定する */
int r128_3d_tex(const struct gfx2_ext *x, const struct gfx2_3d_state *st, u32 unit)
{
    (void)x;
    (void)st;
    (void)unit;
    return OS32_ERR_IO;
}

/* STUB(R8c): 3D の能力を足す */
void r128_3d_caps(GFX2_Caps *out)
{
    (void)out;
}
