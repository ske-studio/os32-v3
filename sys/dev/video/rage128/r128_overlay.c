#include "r128_disp.h"

/* STUB(R6): 動画の面と拡大率を調べる */
int r128_overlay_check(const struct layer_candidate *c, u32 *how)
{
    (void)c;
    *how = GFX2_HOW_SW;
    return 0;
}

/* STUB(R6): 動画の表示設定を書けるまで待つ */
int r128_overlay_prepare(const struct layer_candidate *c, struct layer_res *r, u32 dl_us)
{
    (void)c;
    (void)r;
    (void)dl_us;
    return OS32_ERR_NOSYS;
}

/* STUB(R6): 動画の重ね表示を始める */
int r128_overlay_display(const struct layer_candidate *c, struct layer_res *r, u32 dl_us)
{
    (void)c;
    (void)r;
    (void)dl_us;
    return OS32_ERR_IO;
}

/* STUB(R6): 動画の重ね表示を止める */
int r128_overlay_stop(struct layer_res *r, u32 dl_us)
{
    (void)r;
    (void)dl_us;
    return OS32_ERR_IO;
}

/* STUB(R6): 重ね表示の資源を返す */
void r128_overlay_release(struct layer_res *r)
{
    (void)r;
}
