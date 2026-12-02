#ifndef OS32_PC98_GFX_CONFIG_H
#define OS32_PC98_GFX_CONFIG_H

#define GFX_PREF_AUTO   0   /* 既定: probe 順 (Cirrus → PEGC → 9801) */
#define GFX_PREF_PC98   1   /* 9801 プレーン強制 (probe を行わない) */
#define GFX_PREF_PEGC   2   /* PEGC 強制。probe が通らなければ 9801 へ落とす */
#define GFX_PREF_GEFORCE 4
#define GFX_PREF_TRIDENT 5   /* Explicit only; never part of auto probing. */
#define GFX_PREF_CIRRUS 3   /* Cirrus 強制。probe が通らなければ 9801 へ落とす */

/* The config reader supplies GUI's existing default (0). */
static inline int gfx_geforce_pref(int gui)
{ return gui == 1 ? GFX_PREF_PC98 : GFX_PREF_GEFORCE; }

/* 起動設定から読んだ希望バックエンドを覚える。gfx_init() より前に呼ぶこと
 * (probe の直前に参照される)。範囲外の値は GFX_PREF_AUTO 扱い。 */
void gfx_set_backend_pref(int pref);

/* 現在の希望値 (GFX_PREF_*)。既定は GFX_PREF_AUTO。 */
int  gfx_get_backend_pref(void);

/* Cirrus の実 probe が graphics 境界で試行済みか (成功・失敗とも記録)。 */
int gfx_cirrus_probed(void);

#define GFX_VER_PC98    1
#define GFX_VER_PEGC    2
#define GFX_VER_GEFORCE 4
#define GFX_VER_CIRRUS  3
#define GFX_VER_TRIDENT 5

#endif
